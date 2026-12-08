// Weapon tuning: edits the game's weapon table (CWeaponInfo, see mem.h). The table is shared by
// everyone who uses that weapon, so the changes apply to other people's guns too.
//
// The game's own values are kept and put back when an option goes off or the core unloads. When the
// game reloads its data (another episode, a new game), the value it holds no longer matches what
// we wrote: that's taken as the new original.
#include "game.h"
#include "features.h"
#include "log.h"
#include "mem.h"
#include "scripthook.h"
#include <MinHook.h>
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstring>

namespace Game {
namespace {

// IV-SDK's CWeaponInfo layout (0x110 bytes; the Complete Edition keeps the size).
constexpr int kFireRate = 0x2C, kAccuracy = 0x34, kAccuracyFps = 0x38, kDamage = 0x82, kDamageFps = 0x84,
              kClip = 0x86, kBetweenShots = 0x8C, kReload = 0x94, kReloadFast = 0x98, kReloadCrouch = 0x9C;

struct Values {
    float    fireRate, accuracy, accuracyFps;
    uint16_t damage, damageFps;
    uint32_t betweenShots, reload[3];
    bool operator==(const Values& o) const { return !memcmp(this, &o, sizeof(Values)); }
};

struct Slot { bool known = false, written = false; Values orig{}, wrote{}; };
Slot g_slots[Mem::kWeaponInfoCount];

template <typename T> T Get(uint8_t* w, int off) { T v; memcpy(&v, w + off, sizeof(T)); return v; }
template <typename T> void Put(uint8_t* w, int off, T v) { memcpy(w + off, &v, sizeof(T)); }

Values Read(uint8_t* w)
{
    Values v{};
    v.fireRate = Get<float>(w, kFireRate);
    v.accuracy = Get<float>(w, kAccuracy);
    v.accuracyFps = Get<float>(w, kAccuracyFps);
    v.damage = Get<uint16_t>(w, kDamage);
    v.damageFps = Get<uint16_t>(w, kDamageFps);
    v.betweenShots = Get<uint32_t>(w, kBetweenShots);
    v.reload[0] = Get<uint32_t>(w, kReload);
    v.reload[1] = Get<uint32_t>(w, kReloadFast);
    v.reload[2] = Get<uint32_t>(w, kReloadCrouch);
    return v;
}

void Write(uint8_t* w, const Values& v)
{
    Put(w, kFireRate, v.fireRate);
    Put(w, kAccuracy, v.accuracy);
    Put(w, kAccuracyFps, v.accuracyFps);
    Put(w, kDamage, v.damage);
    Put(w, kDamageFps, v.damageFps);
    Put(w, kBetweenShots, v.betweenShots);
    Put(w, kReload, v.reload[0]);
    Put(w, kReloadFast, v.reload[1]);
    Put(w, kReloadCrouch, v.reload[2]);
}

// Guns only: they have a magazine and a time between shots.
bool IsGun(int id, uint8_t* w)
{
    if (!((id >= 7 && id <= 18) || (id >= 21 && id <= 40))) return false;
    return Get<uint16_t>(w, kClip) > 0 && Get<uint32_t>(w, kBetweenShots) > 0;
}

Values Tuned(const Values& o)
{
    Values v = o;
    if (g_toggles.rapidFire) {
        v.betweenShots = std::max<uint32_t>(o.betweenShots / 3, 40);
        v.fireRate = o.fireRate * 3.0f;
    }
    // Fast reload and perfect accuracy don't touch the table: its reload times don't drive the
    // animation, and its accuracy is the other characters' aim (the player's is the hook above).
    float m = std::clamp(g_toggles.damageMult, 1.0f, 10.0f);
    if (m != 1.0f) {
        v.damage = (uint16_t)std::min(65535.0f, o.damage * m);
        v.damageFps = (uint16_t)std::min(65535.0f, o.damageFps * m);
    }
    return v;
}

// ---- Perfect accuracy -------------------------------------------------------------------------
// The weapon table's accuracy only steers other characters. The player's spread is added by
// CWeapon::DoAccuracy (FusionFix's name; __thiscall(weapon, ped, start, end), moves `end` off the
// aim line). The hook skips it for the player only, so enemies keep missing as before.
using DoAccuracyFn = void(__thiscall*)(void* weapon, void* ped, float* start, float* end);
DoAccuracyFn      g_doAccuracy = nullptr;     // the game's function (trampoline)
void*             g_doAccuracyAt = nullptr;
bool              g_ownMinHook = false;       // dev build: this core's own MinHook copy
std::atomic<void*> g_playerPtr{ nullptr };    // the player's CPed, refreshed by the script tick
std::atomic<bool>  g_noSpread{ false };

void __fastcall DoAccuracyHook(void* weapon, void*, void* ped, float* start, float* end)
{
    if (ped && g_noSpread.load(std::memory_order_relaxed) && ped == g_playerPtr.load(std::memory_order_relaxed)) return;
    g_doAccuracy(weapon, ped, start, end);
}

void InstallAccuracyHook()
{
    static bool tried = false;
    if (tried) return;
    tried = true;
    uint8_t* at = Mem::Find("weapon spread", "55 8B EC 83 E4 F0 83 EC 68 56 8B 75 08 57 8D 44 24 5C 50 8D 44 24 44 50 8D 44 24 68 50 56");
    if (!at) return;
    MH_STATUS s = MH_Initialize();
    if (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED) { Log("Weapon tuning: MinHook init failed (%s)", MH_StatusToString(s)); return; }
    g_ownMinHook = s == MH_OK;
    if (MH_CreateHook(at, (void*)&DoAccuracyHook, (void**)&g_doAccuracy) != MH_OK || MH_EnableHook(at) != MH_OK) {
        Log("Weapon tuning: couldn't hook the spread function");
        MH_RemoveHook(at);
        return;
    }
    g_doAccuracyAt = at;
    Log("Weapon tuning: spread function hooked at +%X", (unsigned)(at - (uint8_t*)GetModuleHandleA(nullptr)));
}

// ---- Fast reload ------------------------------------------------------------------------------
// Reloads are animation-driven (the table's times and the game's fast reload perk didn't change
// them). Instead the magazine is topped up from your spare ammo just before it runs dry, so the
// reload never has to happen. Ammo is still used up.
void TickInstantReload()
{
    int me = PlayerPed();
    if (!me || PlayerVehicle()) return;
    unsigned weapon = 0, clip = 0, maxClip = 0, total = 0;
    NATIVE(void, GET_CURRENT_CHAR_WEAPON, me, &weapon);
    if (!weapon || weapon > 40) return;
    NATIVE(void, GET_AMMO_IN_CLIP, me, weapon, &clip);
    NATIVE(void, GET_MAX_AMMO_IN_CLIP, me, weapon, &maxClip);
    NATIVE(void, GET_AMMO_IN_CHAR_WEAPON, me, weapon, &total);
    if (maxClip < 2 || clip > 1 || total <= clip) return;
    unsigned fill = std::min(maxClip, total);
    if (fill > clip) NATIVE(void, SET_AMMO_IN_CLIP, me, weapon, fill);
}

bool AnyTuning() { return g_toggles.rapidFire || g_toggles.damageMult != 1.0f; }

} // namespace

void TickWeaponTuning()
{
    static DWORD last = 0;
    static bool loggedBad = false;
    if (int me = PlayerPed()) g_playerPtr.store(Mem::FromHandle(Mem::PedPool(), me), std::memory_order_relaxed);
    else g_playerPtr.store(nullptr, std::memory_order_relaxed);
    if (g_toggles.perfectAim) InstallAccuracyHook();
    if (g_noSpread.exchange(g_toggles.perfectAim) != g_toggles.perfectAim)
        Log("Weapon tuning: player spread %s%s", g_toggles.perfectAim ? "off" : "back on", g_doAccuracyAt ? "" : " (hook missing)");
    if (g_toggles.fastReload) TickInstantReload();
    DWORD now = GetTickCount();
    if (now - last < 500) return;
    last = now;
    bool any = AnyTuning();
    bool anyWritten = false;
    for (const Slot& s : g_slots) anyWritten |= s.written;
    if (!any && !anyWritten) return;
    if (!Mem::WeaponInfoOk()) {
        if (!loggedBad) { loggedBad = true; Log("Weapon tuning: the weapon table didn't check out, nothing changed"); }
        return;
    }
    int changed = 0;
    for (int id = 0; id < Mem::kWeaponInfoCount; ++id) {
        uint8_t* w = Mem::WeaponInfo(id);
        if (!w || !IsGun(id, w)) continue;
        Slot& s = g_slots[id];
        Values cur = Read(w);
        if (!s.known || (s.written && !(cur == s.wrote)) || (!s.written && !(cur == s.orig))) {
            s.orig = cur;            // first look, or the game reloaded its data
            s.known = true;
            s.written = false;
        }
        Values want = Tuned(s.orig);
        if (want == s.orig) {
            if (s.written) { Write(w, s.orig); s.written = false; ++changed; }
            continue;
        }
        if (!s.written || !(want == s.wrote)) {
            if (id == 7) {
                Log("Weapon tuning: pistol reload %u->%u ms, between shots %u->%u ms, fire rate %.2f->%.2f, accuracy %.2f->%.2f, damage %u->%u",
                    s.orig.reload[0], want.reload[0], s.orig.betweenShots, want.betweenShots, s.orig.fireRate, want.fireRate,
                    s.orig.accuracy, want.accuracy, s.orig.damage, want.damage);
            }
            Write(w, want);
            s.wrote = want;
            s.written = true;
            ++changed;
        }
    }
    if (changed) Log("Weapon tuning: %d weapons updated", changed);
}

void RestoreWeaponTuning()
{
    g_noSpread = false;
    if (g_doAccuracyAt) {
        MH_DisableHook(g_doAccuracyAt);
        Sleep(50);                       // a game thread inside the hook gets out before this core goes away
        MH_RemoveHook(g_doAccuracyAt);
        g_doAccuracyAt = nullptr;
    }
    if (g_ownMinHook) { MH_Uninitialize(); g_ownMinHook = false; }
    if (!Mem::WeaponInfoOk()) return;
    int n = 0;
    for (int id = 0; id < Mem::kWeaponInfoCount; ++id) {
        Slot& s = g_slots[id];
        uint8_t* w = Mem::WeaponInfo(id);
        if (!w || !s.written) continue;
        if (Read(w) == s.wrote) { Write(w, s.orig); ++n; }
        s.written = false;
    }
    if (n) Log("Weapon tuning: game values restored for %d weapons", n);
}

}
