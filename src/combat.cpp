// Aimbot ("silent aim"). While you aim a gun, the target nearest the crosshair is picked (enemies,
// police and/or everyone, as chosen) and your shots go to its head or chest: the bullet spread hook
// (weapontune.cpp, CWeapon::DoAccuracy) points each of the player's shots at the target. The camera
// stays where you put it.
//
// Turning the camera itself was tried at length (2026-12-08, see NOTES.md): the aim camera's angles
// are recomputed by the game every frame (CCamAimWeapon::AimFree) from state we couldn't drive.
#include "game.h"
#include "features.h"
#include "log.h"
#include "mem.h"
#include "scripthook.h"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <vector>

namespace Game::Combat {
namespace {

constexpr float kDeg = 57.2957795f;

float Dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// ---------------------------------------------------------------------------------------------
// The view (game camera matrix, camera pool): where the crosshair points
// ---------------------------------------------------------------------------------------------
struct View { bool ok = false; float pos[3]{}, fwd[3]{}; float heading = 0, pitch = 0; };

int g_posOff = -1;       // offset of the matrix position row in the camera object
int g_fwdRow = -1;       // 0..2: which row (posOff - 0x30 + row*0x10) points forward

uint8_t* CamObject(int handle)
{
    if (!handle) return nullptr;
    uint8_t* o = (uint8_t*)Mem::FromHandle(Mem::CamPool(), handle);
    Mem::Pool* p = Mem::CamPool();
    return (o && p && Mem::Readable(o, p->itemSize)) ? o : nullptr;
}

View ReadView(int me)
{
    View v;
    int cam = 0;
    NATIVE(void, GET_GAME_CAM, &cam);
    uint8_t* o = CamObject(cam);
    if (!o) return v;
    int size = std::min(Mem::CamPool()->itemSize, 0x400);
    float pos[3] = {};
    NATIVE(void, GET_CAM_POS, cam, &pos[0], &pos[1], &pos[2]);
    auto at = [&](int off) { return (float*)(o + off); };
    auto posMatches = [&](int off) {
        float* f = at(off);
        return fabsf(f[0] - pos[0]) < 0.05f && fabsf(f[1] - pos[1]) < 0.05f && fabsf(f[2] - pos[2]) < 0.05f;
    };
    if (g_posOff < 0 || g_posOff + 12 > size || !posMatches(g_posOff)) {
        g_posOff = -1;
        for (int off = 0x30; off + 12 <= size; off += 4) if (posMatches(off)) { g_posOff = off; break; }
        static int logged = 0;
        if (g_posOff >= 0 && logged++ < 3) Log("Aimbot: camera matrix position row at +0x%X", g_posOff);
        if (g_posOff < 0) return v;
        g_fwdRow = -1;
    }
    float me3[3] = {};
    CharPosition(me, me3);      // in a vehicle: the vehicle's position (the camera follows it)
    float toMe[3] = { me3[0] - pos[0], me3[1] - pos[1], me3[2] - pos[2] };
    float len = sqrtf(Dot(toMe, toMe));
    if (g_fwdRow < 0 && len > 0.5f) {
        // The forward row is the unit row that points most at the player (behind whom the camera sits).
        float best = 0.3f;
        for (int r = 0; r < 3; ++r) {
            float* row = at(g_posOff - 0x30 + r * 0x10);
            float l = sqrtf(Dot(row, row));
            if (fabsf(l - 1.0f) > 0.05f) continue;
            float d = Dot(row, toMe) / len;
            if (d > best) { best = d; g_fwdRow = r; }
        }
        if (g_fwdRow >= 0) Log("Aimbot: camera forward is matrix row %d (%.2f towards the player)", g_fwdRow, best);
        else return v;
    }
    if (g_fwdRow < 0) return v;
    float* f = at(g_posOff - 0x30 + g_fwdRow * 0x10);
    memcpy(v.pos, pos, sizeof(pos));
    memcpy(v.fwd, f, sizeof(v.fwd));
    v.heading = atan2f(-f[0], f[1]);
    v.pitch = asinf(std::clamp(f[2], -1.0f, 1.0f));
    v.ok = true;
    return v;
}

// ---------------------------------------------------------------------------------------------
// Targets
// ---------------------------------------------------------------------------------------------
struct Target { int ped; float x, y, z, dist, angle; };
std::set<int> g_enemyBlips, g_friendBlips;
std::set<int> g_enemyCars;                      // vehicles with an enemy blip: everyone inside is an enemy
DWORD g_blipsAt = 0;
std::map<int, DWORD> g_attackers;
std::map<int, std::pair<DWORD, bool>> g_seen;   // visibility cache
int g_locked = 0;

bool IsGunId(int id) { return (id >= 7 && id <= 18) || (id >= 21 && id <= 35); }

void RefreshBlips()
{
    DWORD now = GetTickCount();
    if (now - g_blipsAt < 500) return;
    g_blipsAt = now;
    std::vector<BlipInfo> blips;
    ScanBlips(blips);
    g_enemyBlips.clear(); g_friendBlips.clear(); g_enemyCars.clear();
    for (const BlipInfo& b : blips) {
        int ped = b.type == kBlipChar ? b.entity : 0;
        if (b.type == kBlipCar && b.entity && NATIVE(bool, DOES_VEHICLE_EXIST, b.entity)) {
            NATIVE(void, GET_DRIVER_OF_CAR, b.entity, &ped);
            if (!FriendlyBlipColour(b.colour) && b.colour != 5) g_enemyCars.insert(b.entity);
        }
        if (!ped) continue;
        if (FriendlyBlipColour(b.colour)) g_friendBlips.insert(ped);
        else if (b.colour != 5) g_enemyBlips.insert(ped);
    }
}

bool Allowed(int me, int ped)
{
    if (g_friendBlips.count(ped) || IsBodyguard(ped)) return false;
    int g = 0;
    NATIVE(void, GET_PLAYER_GROUP, PlayerIndex(), &g);
    if (g && NATIVE(bool, IS_GROUP_MEMBER, ped, g)) return false;
    if (IsCop(ped)) return g_toggles.aimCops;   // same groups as the ESP colours: police are always "Police"
    DWORD now = GetTickCount();
    if (NATIVE(bool, HAS_CHAR_BEEN_DAMAGED_BY_CHAR, me, ped, false)) g_attackers[ped] = now;
    bool attacker = g_attackers.count(ped) && now - g_attackers[ped] < 30000;
    int car = 0;
    if (!g_enemyCars.empty() && NATIVE(bool, IS_CHAR_IN_ANY_CAR, ped)) NATIVE(void, GET_CAR_CHAR_IS_USING, ped, &car);
    if (g_enemyBlips.count(ped) || attacker || (car && g_enemyCars.count(car))) return g_toggles.aimEnemies;
    return g_toggles.aimOthers;
}

bool Visible(int me, int ped)
{
    DWORD now = GetTickCount();
    auto it = g_seen.find(ped);
    if (it != g_seen.end() && now - it->second.first < 150) return it->second.second;
    // The player's own "spotted" list isn't always kept up, so it also counts when they can see us.
    // People in vehicles (helicopter crews...) rarely count as "spotted": on screen is enough for them.
    bool vis = NATIVE(bool, HAS_CHAR_SPOTTED_CHAR, me, ped) || NATIVE(bool, HAS_CHAR_SPOTTED_CHAR, ped, me) ||
               (NATIVE(bool, IS_CHAR_IN_ANY_CAR, ped) && NATIVE(bool, IS_CHAR_ON_SCREEN, ped));
    g_seen[ped] = { now, vis };
    return vis;
}

// The point to aim at: the head or chest bone, or a guess from the body position.
void AimPoint(int ped, float* out)
{
    float c[3] = {};
    bool inCar = CharPosition(ped, c);
    float b[4] = {};
    NATIVE(void, GET_PED_BONE_POSITION, ped, g_toggles.aimBone == 0 ? 1205u : 1203u, 0.0f, 0.0f, 0.0f, b);
    float dx = b[0] - c[0], dy = b[1] - c[1], dz = b[2] - c[2];
    static int bonePath = -1;
    // In a vehicle the seat can be metres from the vehicle's centre (helicopters, buses).
    bool boneOk = dx * dx + dy * dy + dz * dz < (inCar ? 36.0f : 2.0f) && (b[0] != 0 || b[1] != 0);
    if (bonePath != (int)boneOk) { bonePath = boneOk; Log("Aimbot: aiming at %s", boneOk ? "the bone position" : "a point above the body (no bone position)"); }
    if (boneOk) { memcpy(out, b, 12); return; }
    memcpy(out, c, 12);
    out[2] += g_toggles.aimBone == 0 ? 0.6f : 0.2f;
}

// ---------------------------------------------------------------------------------------------
// The target handed to the shot hook (script thread writes, game thread reads; seqlock)
// ---------------------------------------------------------------------------------------------
float g_point[3];
std::atomic<uint32_t> g_pointSeq{ 0 };
std::atomic<DWORD> g_pointAt{ 0 };       // 0: no target
std::atomic<bool>  g_ovAiming{ false };
std::atomic<float> g_ovFov{ 0 };

void Publish(const float* p)
{
    uint32_t s = g_pointSeq.load(std::memory_order_relaxed);
    g_pointSeq.store(s + 1, std::memory_order_release);     // odd: being written
    memcpy(g_point, p, 12);
    g_pointSeq.store(s + 2, std::memory_order_release);
    g_pointAt.store(GetTickCount(), std::memory_order_release);
}

void Pick(int me, const View& v)
{
    RefreshBlips();
    static std::vector<int> peds;
    CollectPeds(peds);
    int myCar = PlayerVehicle();        // drive-by: never the people in our own vehicle
    float cosFov = cosf(std::clamp(g_toggles.aimFov, 1.0f, 90.0f) / kDeg);
    Target best{};
    int seen = 0, notAllowed = 0, hidden = 0;   // why nobody was picked, for the log
    float bestScore = 1e9f;
    for (int ped : peds) {
        if (ped == me || (myCar && NATIVE(bool, IS_CHAR_IN_CAR, ped, myCar)) || NATIVE(bool, IS_CHAR_DEAD, ped) || NATIVE(bool, IS_CHAR_INJURED, ped)) continue;
        // Rough check on the body position first (cheap), then the exact aim point.
        float body[3] = {};
        CharPosition(ped, body);
        float bd[3] = { body[0] - v.pos[0], body[1] - v.pos[1], body[2] - v.pos[2] };
        float bdist = sqrtf(Dot(bd, bd));
        if (bdist < 1.0f || bdist > g_toggles.aimDist + 2.0f || Dot(bd, v.fwd) / bdist < cosFov - 0.05f) continue;
        ++seen;
        if (!Allowed(me, ped)) { ++notAllowed; continue; }
        float p[3];
        AimPoint(ped, p);
        float d[3] = { p[0] - v.pos[0], p[1] - v.pos[1], p[2] - v.pos[2] };
        float dist = sqrtf(Dot(d, d));
        if (dist < 1.0f || dist > g_toggles.aimDist) continue;
        float c = Dot(d, v.fwd) / dist;
        if (c < cosFov) continue;
        if (g_toggles.aimVisible && !Visible(me, ped)) { ++hidden; continue; }
        float score = acosf(std::clamp(c, -1.0f, 1.0f));
        if (ped == g_locked) score *= 0.5f;                 // stay on the current target unless another is much closer
        if (score < bestScore) { bestScore = score; best = { ped, p[0], p[1], p[2], dist, score }; }
    }
    if (!best.ped) {
        g_locked = 0;
        g_pointAt.store(0);
        static DWORD lastWhy = 0;
        DWORD now = GetTickCount();
        if (seen && now - lastWhy > 5000) {
            lastWhy = now;
            Log("Aimbot: %d people near the crosshair, none picked (%d not in the chosen groups, %d not visible)", seen, notAllowed, hidden);
        }
        return;
    }
    if (best.ped != g_locked) {
        g_locked = best.ped;
        static int logged = 0;
        if (logged++ < 10) Log("Aimbot: target %d at %.1f m, %.1f degrees from the crosshair", best.ped, best.dist, best.angle * kDeg);
    }
    float pt[3] = { best.x, best.y, best.z };
    Publish(pt);
}

} // namespace

bool TargetPoint(float* out)
{
    DWORD at = g_pointAt.load(std::memory_order_acquire);
    if (!at || GetTickCount() - at > 250) return false;     // stale: the script thread stopped picking
    uint32_t a = g_pointSeq.load(std::memory_order_acquire);
    if (a & 1) return false;
    memcpy(out, g_point, 12);
    return g_pointSeq.load(std::memory_order_acquire) == a;
}

bool GameView(float* pos, float* fwd, float* fovDeg)
{
    int me = PlayerPed();
    if (!me) return false;
    View v = ReadView(me);
    if (!v.ok) return false;
    int cam = 0;
    float fov = 0;
    NATIVE(void, GET_GAME_CAM, &cam);
    if (cam) NATIVE(void, GET_CAM_FOV, cam, &fov);
    if (fov < 5.0f || fov > 150.0f) return false;
    memcpy(pos, v.pos, 12);
    memcpy(fwd, v.fwd, 12);
    *fovDeg = fov;
    return true;
}

Overlay GetOverlay()
{
    Overlay o;
    o.aiming = g_ovAiming.load();
    o.locked = o.aiming && g_pointAt.load() != 0;
    o.camFov = g_ovFov.load();
    return o;
}

void Tick()
{
    g_ovAiming.store(false);
    if (!g_toggles.aimbot) { g_pointAt.store(0); g_locked = 0; return; }
    int me = PlayerPed();
    if (!me || !Mem::CamPool() || !Mem::PedPool()) { g_pointAt.store(0); return; }
    int weapon = 0;
    NATIVE(void, GET_CURRENT_CHAR_WEAPON, me, &weapon);
    bool inCar = PlayerVehicle() != 0;
    bool aiming;
    if (inCar) {
        // Drive-by: the weapon in hand isn't always reported while seated, so any shot counts:
        // aim (right button) or fire (left button). Only the player's bullets are redirected.
        aiming = GameFocused() && (weapon == 0 || IsGunId(weapon)) &&
                 ((GetAsyncKeyState(VK_RBUTTON) & 0x8000) || (GetAsyncKeyState(VK_LBUTTON) & 0x8000));
        static bool logged = false;
        if (aiming && !logged) { logged = true; Log("Aimbot: drive-by aiming (weapon %d)", weapon); }
    } else {
        aiming = GameFocused() && IsGunId(weapon) && (GetAsyncKeyState(VK_RBUTTON) & 0x8000);
    }
    if (!aiming) { g_locked = 0; g_pointAt.store(0); return; }
    int cam = 0;
    float fov = 0;
    NATIVE(void, GET_GAME_CAM, &cam);
    if (cam) NATIVE(void, GET_CAM_FOV, cam, &fov);
    g_ovFov.store(fov);
    g_ovAiming.store(true);
    View v = ReadView(me);
    if (!v.ok) {
        static int reports = 0;
        if (reports++ < 2) Log("Aimbot: aiming but no camera view");
        g_pointAt.store(0);
        return;
    }
    Pick(me, v);
}

}
