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
#include <windows.h>
#include <algorithm>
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
    if (g_toggles.fastReload)
        for (uint32_t& r : v.reload) r = std::max<uint32_t>(r / 4, 150);
    if (g_toggles.rapidFire) {
        v.betweenShots = std::max<uint32_t>(o.betweenShots / 3, 40);
        v.fireRate = o.fireRate * 3.0f;
    }
    if (g_toggles.perfectAim) { v.accuracy = 1.0f; v.accuracyFps = 1.0f; }
    float m = std::clamp(g_toggles.damageMult, 1.0f, 10.0f);
    if (m != 1.0f) {
        v.damage = (uint16_t)std::min(65535.0f, o.damage * m);
        v.damageFps = (uint16_t)std::min(65535.0f, o.damageFps * m);
    }
    return v;
}

bool AnyTuning() { return g_toggles.fastReload || g_toggles.rapidFire || g_toggles.perfectAim || g_toggles.damageMult != 1.0f; }

} // namespace

void TickWeaponTuning()
{
    static DWORD last = 0;
    static bool loggedBad = false;
    DWORD now = GetTickCount();
    if (now - last < 500) return;
    last = now;
    // Reloading is animation-driven: the table's reload times alone don't shorten it. The game's own
    // fast reload perk does (renewed every half second, in case a respawn or mission resets it).
    static bool fastSet = false;
    if (g_toggles.fastReload || fastSet) {
        if (PlayerPed()) NATIVE(void, SET_PLAYER_FAST_RELOAD, PlayerIndex(), g_toggles.fastReload);
        if (fastSet != g_toggles.fastReload) Log("Weapon tuning: fast reload perk %s", g_toggles.fastReload ? "on" : "off");
        fastSet = g_toggles.fastReload;
    }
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
