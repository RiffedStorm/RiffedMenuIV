// Missions tab: help during missions. Everything here reads the map blips the mission scripts
// make (enemies red, partners blue/green, the destination yellow), plus the script engine's
// thread list for the mission's name (mem.cpp).
#include "game.h"
#include "features.h"
#include "i18n.h"
#include "log.h"
#include "mem.h"
#include "scripthook.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <set>
#include <string>

namespace Game {

namespace {

SRWLOCK     g_nameLock = SRWLOCK_INIT;
std::string g_missionName;       // read by the menu (render thread)
std::set<int> g_godFriends;      // peds we made invincible, to undo it

// Blip sprites walked by ScanBlips. Mission blips (destinations, characters, cars) use the low
// ones; 8 is the player's waypoint. The rest are fixed map icons (shops, safehouses...).
constexpr int kMaxSprite = 12;

int PlayerGroup() { int g = 0; NATIVE(void, GET_PLAYER_GROUP, PlayerIndex(), &g); return g; }

bool InPlayerGroup(int ped)
{
    int g = PlayerGroup();
    return g && NATIVE(bool, IS_GROUP_MEMBER, ped, g);
}

bool Alive(int ped) { return ped && NATIVE(bool, DOES_CHAR_EXIST, ped) && !NATIVE(bool, IS_CHAR_DEAD, ped); }

// Each (sprite, type, colour) seen once goes to the log, to learn what the missions use.
void NoteBlip(const BlipInfo& b)
{
    static std::set<int> seen;
    int key = (b.sprite << 16) | (b.type << 8) | (b.colour & 0xFF);
    if (seen.size() < 200 && seen.insert(key).second)
        Log("Blip seen: sprite %d, type %d, colour %d (%.0f %.0f %.0f)", b.sprite, b.type, b.colour, b.x, b.y, b.z);
}

float Dist2(float ax, float ay, float bx, float by) { return (ax - bx) * (ax - bx) + (ay - by) * (ay - by); }

} // namespace

bool FriendlyBlipColour(int colour) { return colour == 2 || colour == 3; }   // green, blue (roman2.sco marks Roman with 3)

void ScanBlips(std::vector<BlipInfo>& out)
{
    out.clear();
    for (int sprite = 0; sprite <= kMaxSprite; ++sprite) {
        int blip = NATIVE(int, GET_FIRST_BLIP_INFO_ID, sprite);
        for (int guard = 0; blip && guard < 64; ++guard, blip = NATIVE(int, GET_NEXT_BLIP_INFO_ID, sprite)) {
            BlipInfo b{};
            b.blip = blip;
            b.sprite = sprite;
            b.type = (int)NATIVE(unsigned, GET_BLIP_INFO_ID_TYPE, blip);
            int colour = 0;
            NATIVE(void, GET_BLIP_COLOUR, blip, &colour);
            b.colour = colour;
            if (b.type == kBlipChar) b.entity = NATIVE(int, GET_BLIP_INFO_ID_PED_INDEX, blip);
            else if (b.type == kBlipCar) b.entity = NATIVE(int, GET_BLIP_INFO_ID_CAR_INDEX, blip);
            float v[4] = {};
            NATIVE(void, GET_BLIP_COORDS, blip, v);
            b.x = v[0]; b.y = v[1]; b.z = v[2];
            NoteBlip(b);
            out.push_back(b);
        }
    }
}

const char* MissionName()
{
    static thread_local std::string copy;
    AcquireSRWLockShared(&g_nameLock);
    copy = g_missionName;
    ReleaseSRWLockShared(&g_nameLock);
    return copy.c_str();
}

// The destination: a coordinate blip (not the waypoint), else a yellow one, else a partner to
// meet, else a car to get. The nearest of the best kind.
void TeleportToObjective()
{
    int ped = PlayerPed();
    if (!ped) return;
    std::vector<BlipInfo> blips;
    ScanBlips(blips);
    float px = 0, py = 0, pz = 0;
    NATIVE(void, GET_CHAR_COORDINATES, ped, &px, &py, &pz);
    auto rank = [&](const BlipInfo& b) -> int {
        if (b.sprite == 8 || (b.x == 0 && b.y == 0)) return 0;
        if (b.type == kBlipCoord) return 4;
        if (b.colour == 5) return 3;
        if (b.type == kBlipChar && FriendlyBlipColour(b.colour) && b.entity != ped && !IsBodyguard(b.entity)) return 2;
        if (b.type == kBlipCar && b.entity != PlayerVehicle() && FriendlyBlipColour(b.colour)) return 1;
        return 0;
    };
    const BlipInfo* best = nullptr;
    int bestRank = 0;
    for (const BlipInfo& b : blips) {
        int r = rank(b);
        if (r > bestRank || (r == bestRank && r && Dist2(b.x, b.y, px, py) < Dist2(best->x, best->y, px, py))) { best = &b; bestRank = r; }
    }
    if (!best) { Features::NotifyPush(T("No mission objective on the map")); return; }
    Log("Objective teleport: sprite %d type %d colour %d at %.1f %.1f %.1f (rank %d)", best->sprite, best->type, best->colour, best->x, best->y, best->z, bestRank);
    // Next to a character or car, not on top of it.
    float x = best->x, y = best->y;
    if (best->type != kBlipCoord) { x += 2.5f; y += 2.5f; }
    StartTeleportTo(x, y, 0, false, "Teleported to the objective");
}

// Characters with an enemy (red) blip, and the people in cars with one.
void KillMissionEnemies()
{
    int me = PlayerPed();
    if (!me) return;
    std::vector<BlipInfo> blips;
    ScanBlips(blips);
    std::set<int> targets;
    for (const BlipInfo& b : blips) {
        if (FriendlyBlipColour(b.colour) || b.colour == 5) continue;
        if (b.type == kBlipChar && b.entity != me && !IsBodyguard(b.entity)) targets.insert(b.entity);
        if (b.type == kBlipCar && b.entity && b.entity != PlayerVehicle() && NATIVE(bool, DOES_VEHICLE_EXIST, b.entity)) {
            int d = 0;
            NATIVE(void, GET_DRIVER_OF_CAR, b.entity, &d);
            if (d && d != me) targets.insert(d);
            unsigned seats = 0;
            NATIVE(void, GET_MAXIMUM_NUMBER_OF_PASSENGERS, b.entity, &seats);
            for (unsigned s = 0; s < seats && s < 8; ++s) {
                int p = 0;
                NATIVE(void, GET_CHAR_IN_CAR_PASSENGER_SEAT, b.entity, s, &p);
                if (p && p != me) targets.insert(p);
            }
        }
    }
    int killed = 0;
    for (int p : targets) {
        if (!Alive(p) || InPlayerGroup(p) || IsBodyguard(p)) continue;
        NATIVE(void, EXPLODE_CHAR_HEAD, p);
        ++killed;
    }
    Log("Kill mission enemies: %d of %d", killed, (int)targets.size());
    char msg[96];
    snprintf(msg, sizeof(msg), T("Enemies killed: %d"), killed);
    Features::NotifyPush(killed ? msg : T("No mission enemies on the map"));
}

// Learning aid: every mission character is logged once, with what tells partners from enemies.
static void LogMissionPeds(DWORD now, int me)
{
    static DWORD last = 0;
    static std::set<int> logged;
    static std::string forMission;
    if (now - last < 2000 || !me) return;
    last = now;
    std::string mission = Mem::MissionScript();
    if (mission != forMission) { forMission = mission; logged.clear(); }
    if (mission.empty()) return;
    Mem::Pool* pool = Mem::PedPool();
    if (!pool) return;
    std::vector<BlipInfo> blips;
    bool scanned = false;
    int g = PlayerGroup(), car = PlayerVehicle();
    for (int i = 0; i < pool->size; ++i) {
        if (!Mem::PoolSlot(pool, i)) continue;
        int p = Mem::PoolHandle(pool, i);
        if (p == me || logged.count(p) || !NATIVE(bool, IS_PED_A_MISSION_PED, p)) continue;
        logged.insert(p);
        if (!scanned) { ScanBlips(blips); scanned = true; }
        int colour = -1;
        for (const BlipInfo& b : blips) if (b.type == kBlipChar && b.entity == p) colour = b.colour;
        unsigned model = 0; int type = 0;
        NATIVE(void, GET_CHAR_MODEL, p, &model);
        NATIVE(void, GET_PED_TYPE, p, &type);
        Log("Mission ped %d (%s): model %08X type %d blip colour %d, group %d, my car %d, fighting %d", p, mission.c_str(), model, type, colour,
            g && NATIVE(bool, IS_GROUP_MEMBER, p, g) ? 1 : 0, car && NATIVE(bool, IS_CHAR_IN_CAR, p, car) ? 1 : 0, NATIVE(bool, IS_PED_IN_COMBAT, p) ? 1 : 0);
    }
}

void TickMission()
{
    DWORD now = GetTickCount();
    int me = PlayerPed();

    // Mission name, once a second (also logged when it changes).
    static DWORD lastName = 0;
    if (now - lastName > 1000) {
        lastName = now;
        std::string name = Mem::MissionScript();
        AcquireSRWLockExclusive(&g_nameLock);
        bool changed = name != g_missionName;
        std::string old = g_missionName;
        g_missionName = name;
        ReleaseSRWLockExclusive(&g_nameLock);
        if (changed) Log(name.empty() ? "Mission script ended (%s)" : "Mission script: %s", name.empty() ? old.c_str() : name.c_str());
    }

    // Invincible partners: friendly blips and the player's group, every second.
    static DWORD lastFriends = 0;
    if (g_toggles.friendliesGod && me && now - lastFriends > 1000) {
        lastFriends = now;
        std::vector<BlipInfo> blips;
        ScanBlips(blips);
        std::set<int> friends;
        for (const BlipInfo& b : blips) if (b.type == kBlipChar && FriendlyBlipColour(b.colour)) friends.insert(b.entity);
        int g = PlayerGroup();
        for (int i = 0; g && i < 8; ++i) { int p = 0; NATIVE(void, GET_GROUP_MEMBER, g, i, &p); if (p) friends.insert(p); }
        // Mission characters riding with the player (partners usually do; most missions don't
        // give them a blip while they sit in your car).
        if (int car = PlayerVehicle()) {
            if (Mem::Pool* pool = Mem::PedPool())
                for (int i = 0; i < pool->size; ++i) {
                    if (!Mem::PoolSlot(pool, i)) continue;
                    int p = Mem::PoolHandle(pool, i);
                    if (p != me && NATIVE(bool, IS_PED_A_MISSION_PED, p) && NATIVE(bool, IS_CHAR_IN_CAR, p, car)) friends.insert(p);
                }
        }
        for (int p : friends) {
            if (p == me || IsBodyguard(p) || !Alive(p)) continue;
            NATIVE(void, SET_CHAR_INVINCIBLE, p, true);
            NATIVE(void, SET_CHAR_PROOFS, p, true, true, true, true, true);
            if (g_godFriends.insert(p).second) Log("Invincible friendly: ped %d", p);
        }
    } else if (!g_toggles.friendliesGod && !g_godFriends.empty()) {
        for (int p : g_godFriends) {
            if (!p || !NATIVE(bool, DOES_CHAR_EXIST, p) || IsBodyguard(p)) continue;
            NATIVE(void, SET_CHAR_INVINCIBLE, p, false);
            NATIVE(void, SET_CHAR_PROOFS, p, false, false, false, false, false);
        }
        g_godFriends.clear();
    }

    LogMissionPeds(now, me);

    // Cutscene skip. The mission scripts wait for HAS_CUTSCENE_FINISHED after HAS_CUTSCENE_LOADED
    // (in free roam both are true). Experimental: STOP_CUTSCENE, logged to learn what it does.
    static DWORD playingSince = 0;
    static int stops = 0;
    bool playing = NATIVE(bool, HAS_CUTSCENE_LOADED) && !NATIVE(bool, HAS_CUTSCENE_FINISHED);
    if (!playing) {
        if (playingSince) Log("Cutscene: ended after %lu ms (%d stop calls)", now - playingSince, stops);
        playingSince = 0;
        stops = 0;
    } else {
        if (!playingSince) { playingSince = now; Log("Cutscene: playing"); }
        // One call only: repeating it made the screen fade in a loop and stall on a loading screen.
        if (g_toggles.skipCutscenes && now - playingSince > 1500 && stops < 1) {
            NATIVE(void, STOP_CUTSCENE);
            ++stops;
            Log("Cutscene: STOP_CUTSCENE (try %d)", stops);
        }
    }
}

}
