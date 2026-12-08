#include "game.h"
#include "config.h"
#include "features.h"
#include "i18n.h"
#include "log.h"
#include "mem.h"
#include "menu.h"
#include "scripthook.h"
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>

// Native signatures used here (GTA IV): handles (Player, Ped, Vehicle) are ints, "out"
// arguments are pointers, floats travel as their bit pattern. Every native is looked up by
// name; one this build doesn't have is logged once and then skipped (it returns 0).

namespace Game {

const char* const kVehicleCategories[] = {
    "Sports", "Muscle", "Sedans & coupes", "SUVs & pickups", "Emergency", "Motorcycles",
    "Commercial", "Helicopters", "Boats", "Episodes (TLAD / TBoGT)",
};
const int kVehicleCategoryCount = (int)(sizeof(kVehicleCategories) / sizeof(kVehicleCategories[0]));

const VehicleEntry kVehicles[] = {
    // Sports
    { "INFERNUS", "Infernus", 0 }, { "TURISMO", "Turismo", 0 }, { "SUPERGT", "Super GT", 0 },
    { "COMET", "Comet", 0 }, { "BANSHEE", "Banshee", 0 }, { "COQUETTE", "Coquette", 0 },
    { "SULTANRS", "Sultan RS", 0 }, { "FELTZER", "Feltzer", 0 }, { "SULTAN", "Sultan", 0 },
    { "FUTO", "Futo", 0 }, { "BLISTA", "Blista Compact", 0 },
    // Muscle
    { "DUKES", "Dukes", 1 }, { "SABREGT", "Sabre GT", 1 }, { "SABRE", "Sabre", 1 },
    { "STALION", "Stallion", 1 }, { "VIGERO", "Vigero", 1 }, { "RUINER", "Ruiner", 1 },
    { "BUCCANEER", "Buccaneer", 1 }, { "FACTION", "Faction", 1 }, { "VOODOO", "Voodoo", 1 },
    { "PEYOTE", "Peyote", 1 },
    // Sedans & coupes
    { "COGNOSCENTI", "Cognoscenti", 2 }, { "PMP600", "PMP 600", 2 }, { "SCHAFTER", "Schafter", 2 },
    { "ORACLE", "Oracle", 2 }, { "SENTINEL", "Sentinel", 2 }, { "PRES", "Presidente", 2 },
    { "WASHINGTON", "Washington", 2 }, { "INTRUDER", "Intruder", 2 }, { "FEROCI", "Feroci", 2 },
    { "MERIT", "Merit", 2 }, { "ESPERANTO", "Esperanto", 2 }, { "STRETCH", "Stretch", 2 },
    // SUVs & pickups
    { "PATRIOT", "Patriot", 3 }, { "CAVALCADE", "Cavalcade", 3 }, { "HUNTLEY", "Huntley Sport", 3 },
    { "LANDSTALKER", "Landstalker", 3 }, { "FXT", "FXT", 3 }, { "REBLA", "Rebla", 3 },
    { "HABANERO", "Habanero", 3 }, { "RANCHER", "Rancher", 3 }, { "BOBCAT", "Bobcat", 3 },
    // Emergency
    { "POLICE", "Police Cruiser", 4 }, { "POLICE2", "Police Patrol", 4 }, { "NOOSE", "NOOSE Cruiser", 4 },
    { "FBI", "FIB Buffalo", 4 }, { "POLPATRIOT", "Police Patriot", 4 }, { "NSTOCKADE", "NOOSE Stockade", 4 },
    { "PSTOCKADE", "Police Stockade", 4 }, { "AMBULANCE", "Ambulance", 4 }, { "FIRETRUK", "Fire Truck", 4 },
    // Motorcycles
    { "NRG900", "NRG 900", 5 }, { "PCJ", "PCJ 600", 5 }, { "HELLFURY", "Hellfury", 5 },
    { "SANCHEZ", "Sanchez", 5 }, { "FREEWAY", "Freeway", 5 }, { "ZOMBIEB", "Zombie", 5 },
    { "FAGGIO", "Faggio", 5 },
    // Commercial
    { "TAXI", "Taxi", 6 }, { "CABBY", "Cabby", 6 }, { "BUS", "Bus", 6 }, { "PHANTOM", "Phantom", 6 },
    { "FLATBED", "Flatbed", 6 }, { "MULE", "Mule", 6 }, { "YANKEE", "Yankee", 6 }, { "PACKER", "Packer", 6 },
    { "TRASH", "Trashmaster", 6 }, { "BURRITO", "Burrito", 6 }, { "PONY", "Pony", 6 },
    { "MRTASTY", "Mr. Tasty", 6 }, { "FORKLIFT", "Forklift", 6 },
    // Helicopters
    { "ANNIHILATOR", "Annihilator", 7 }, { "MAVERICK", "Maverick", 7 }, { "POLMAV", "Police Maverick", 7 },
    { "TOURMAV", "Tour Maverick", 7 },
    // Boats
    { "JETMAX", "Jetmax", 8 }, { "PREDATOR", "Police Predator", 8 }, { "SQUALO", "Squalo", 8 },
    { "TROPIC", "Tropic", 8 }, { "MARQUIS", "Marquis", 8 }, { "DINGHY", "Dinghy", 8 },
    { "REEFER", "Reefer", 8 }, { "TUGA", "Tug", 8 },
    // Episodes: only available while playing that episode (the spawner says so otherwise)
    { "BULLET", "Bullet GT", 9 }, { "F620", "F620", 9 }, { "SUPERD", "Super Diamond", 9 },
    { "SERRANO", "Serrano", 9 }, { "AKUMA", "Akuma", 9 }, { "VADER", "Vader", 9 },
    { "BUZZARD", "Buzzard", 9 }, { "SKYLIFT", "Skylift", 9 }, { "APC", "APC", 9 },
    { "SMUGGLER", "Smuggler", 9 }, { "HEXER", "Hexer", 9 }, { "INNOVATION", "Innovation", 9 },
    { "DAEMON", "Daemon", 9 }, { "DOUBLE", "Double T", 9 }, { "HAKUCHOU", "Hakuchou", 9 },
    { "SLAMVAN", "Slamvan", 9 },
};
const int kVehicleCount = (int)(sizeof(kVehicles) / sizeof(kVehicles[0]));

uint32_t Hash(const char* text)
{
    uint32_t h = 0;
    for (const unsigned char* p = (const unsigned char*)text; *p; ++p) {
        h += (uint32_t)tolower(*p);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

const VehicleEntry* VehicleByHash(uint32_t hash)
{
    static uint32_t hashes[sizeof(kVehicles) / sizeof(kVehicles[0])] = {};
    if (!hashes[0]) for (int i = 0; i < kVehicleCount; ++i) hashes[i] = Hash(kVehicles[i].model);
    for (int i = 0; i < kVehicleCount; ++i) if (hashes[i] == hash) return &kVehicles[i];
    return nullptr;
}


void PlaceEntity(int e, bool car, float x, float y, float z);
void Freeze(int e, bool car, bool on);

namespace {

int g_player = -1;   // player index for natives that take a Player
int g_ped = 0;       // player ped handle, 0 when there is none
int g_veh = 0;       // vehicle the player is using, 0 when on foot

// Vehicle we made indestructible, so we can undo it when the toggle goes off or we leave it.
int  g_godVeh = 0;
bool g_godPed = true;    // true at start: if god mode is off, clear it once (a previous core may have set it)

// Teleport to the map waypoint. The game only loads the ground near the player, so: move there
// frozen high above the point, ask for the collision, then look for the ground each frame and
// put the player (or the vehicle they drive) on it. Over open water it lands on the surface after
// 1 s; with neither it gives up after 4 s and drops at sea level.
// A teleport with an exact height (saved spot, typed coordinates) waits frozen at that point
// until the area has loaded, then lets go there.
struct PendingTeleport {
    bool active = false; float x = 0, y = 0, z = 0; bool exactZ = false; float heading = -1;
    int entity = 0; bool car = false; DWORD since = 0; int frames = 0; const char* done = nullptr;
};
PendingTeleport g_tp;

struct PendingSpawn { bool active = false; uint32_t model = 0; bool inside = false; DWORD since = 0; char name[48] = ""; };
PendingSpawn g_spawn;

// Player model change: wait for the model to load, then swap and give back what the old ped carried.
struct PendingModel { bool active = false; bool force = false; uint32_t model = 0; DWORD since = 0; char name[48] = ""; };
PendingModel g_model;
bool g_outfitDirty = false;   // refresh the outfit in LiveState this tick, not in half a second

bool VehicleExists(int v) { return v && NATIVE(bool, DOES_VEHICLE_EXIST, v); }

// The vehicle the player is using. Re-read after anything that can swap or delete it within a tick
// (spawning while in a car: the game may delete the old one at once when it's out of room).
void RefreshVehicle()
{
    g_veh = 0;
    if (g_ped && NATIVE(bool, IS_CHAR_IN_ANY_CAR, g_ped)) {
        int v = 0;
        NATIVE(void, GET_CAR_CHAR_IS_USING, g_ped, &v);
        if (VehicleExists(v)) g_veh = v;
    }
}

void SetVehicleGod(int v, bool on)
{
    if (!VehicleExists(v)) return;
    // Not SET_CAR_CAN_BE_DAMAGED(false): then the health never drops, so dents (which the game
    // still draws) are never noticed and repaired. Proof against everything but collisions; a
    // collision lowers the health and TickVehicle repairs it on the next frame, dents included.
    NATIVE(void, SET_CAR_CAN_BE_DAMAGED, v, true);
    NATIVE(void, SET_CAR_PROOFS, v, on, on, on, false, on);      // bullet, fire, explosion, collision, melee
    NATIVE(void, SET_CAR_CAN_BE_VISIBLY_DAMAGED, v, !on);
    NATIVE(void, SET_CAN_BURST_CAR_TYRES, v, !on);
}

void SetPedGod(bool on)
{
    NATIVE(void, SET_PLAYER_INVINCIBLE, g_player, on);
    NATIVE(void, SET_CHAR_INVINCIBLE, g_ped, on);
    NATIVE(void, SET_CHAR_PROOFS, g_ped, on, on, on, on, on);   // bullet, fire, explosion, collision, melee
    g_godPed = on;
}

void TickPlayerExtras()
{
    static bool first = true, wasFrozen = false;
    static int tiredApplied = -1;
    static DWORD lastRegen = GetTickCount();
    static float healthAcc = 0, armourAcc = 0;

    // Invisible: re-applied every second (a model change or a mission makes the ped visible again).
    static int invisApplied = -1;
    static DWORD lastInvis = 0;
    if (g_toggles.invisible != (invisApplied == 1) || (g_toggles.invisible && GetTickCount() - lastInvis > 1000)) {
        lastInvis = GetTickCount();
        NATIVE(void, SET_CHAR_VISIBLE, g_ped, !g_toggles.invisible);
        invisApplied = g_toggles.invisible ? 1 : 0;
    }

    if (g_toggles.infiniteArmour) {
        unsigned ar = 0;
        NATIVE(void, GET_CHAR_ARMOUR, g_ped, &ar);
        if (ar < 100) NATIVE(void, ADD_ARMOUR_TO_CHAR, g_ped, 100u - ar);
    }

    // Re-applied every second too, in case a mission script changes it.
    static DWORD lastTired = 0;
    if (tiredApplied != (int)g_toggles.neverTired || GetTickCount() - lastTired > 1000) {
        if (g_toggles.neverTired || tiredApplied == 1)
            NATIVE(void, SET_PLAYER_NEVER_GETS_TIRED, g_player, g_toggles.neverTired);
        tiredApplied = g_toggles.neverTired;
        lastTired = GetTickCount();
    }

    // Seatbelt, bikes and being ignored: per ped, so re-applied every second too (model changes,
    // mission scripts). Only touched while on, or once to switch back off.
    static int beltApplied = -1, bikeApplied = -1, ignoreApplied = -1;
    static DWORD lastFlags = 0;
    bool flagsDue = GetTickCount() - lastFlags > 1000;
    if (flagsDue) lastFlags = GetTickCount();
    if (beltApplied != (int)g_toggles.seatbelt || (flagsDue && g_toggles.seatbelt)) {
        NATIVE(void, SET_CHAR_WILL_FLY_THROUGH_WINDSCREEN, g_ped, !g_toggles.seatbelt);
        beltApplied = g_toggles.seatbelt;
    }
    if (bikeApplied != (int)g_toggles.stayOnBike || (flagsDue && g_toggles.stayOnBike)) {
        NATIVE(void, SET_CHAR_CAN_BE_KNOCKED_OFF_BIKE, g_ped, !g_toggles.stayOnBike);
        bikeApplied = g_toggles.stayOnBike;
    }
    static int drownApplied = -1;
    if (drownApplied != (int)g_toggles.noDrown || (flagsDue && g_toggles.noDrown)) {
        NATIVE(void, SET_CHAR_DROWNS_IN_WATER, g_ped, !g_toggles.noDrown);
        NATIVE(void, SET_CHAR_DROWNS_IN_SINKING_VEHICLE, g_ped, !g_toggles.noDrown);
        drownApplied = g_toggles.noDrown;
    }
    if (ignoreApplied != (int)g_toggles.ignoredByAll || (flagsDue && g_toggles.ignoredByAll)) {
        // SET_PLAYER_INVISIBLE_TO_AI did nothing (multiplayer); the story scripts use these.
        NATIVE(void, SET_EVERYONE_IGNORE_PLAYER, g_player, g_toggles.ignoredByAll);
        NATIVE(void, SET_POLICE_IGNORE_PLAYER, g_player, g_toggles.ignoredByAll);
        ignoreApplied = g_toggles.ignoredByAll;
    }

    // Freeze wanted: turning it on keeps the current level; on the first tick the saved one.
    if (g_toggles.freezeWanted && !g_toggles.neverWanted) {
        unsigned w = 0;
        NATIVE(void, STORE_WANTED_LEVEL, g_player, &w);
        if (!wasFrozen && !first) g_toggles.frozenWanted = (int)w;
        if ((int)w != g_toggles.frozenWanted) SetWanted(g_toggles.frozenWanted);
    }
    wasFrozen = g_toggles.freezeWanted && !g_toggles.neverWanted;

    DWORD now = GetTickCount();
    float dt = std::min(now - lastRegen, 1000ul) / 1000.0f;
    lastRegen = now;
    if ((g_toggles.regenHealth || g_toggles.regenArmour) && !NATIVE(bool, IS_CHAR_DEAD, g_ped)) {
        float step = std::clamp(g_toggles.regenRate, 1, 50) * dt;
        if (g_toggles.regenHealth) {
            unsigned hp = 0;
            NATIVE(void, GET_CHAR_HEALTH, g_ped, &hp);
            healthAcc = hp < 200 ? healthAcc + step : 0;
            if (healthAcc >= 1) {
                unsigned add = (unsigned)healthAcc;
                healthAcc -= add;
                NATIVE(void, SET_CHAR_HEALTH, g_ped, std::min(200u, hp + add));
            }
        }
        if (g_toggles.regenArmour) {
            unsigned ar = 0;
            NATIVE(void, GET_CHAR_ARMOUR, g_ped, &ar);
            armourAcc = ar < 100 ? armourAcc + step : 0;
            if (armourAcc >= 1) {
                unsigned add = std::min((unsigned)armourAcc, 100u - ar);
                armourAcc -= (unsigned)armourAcc;
                NATIVE(void, ADD_ARMOUR_TO_CHAR, g_ped, add);
            }
        }
    }
    first = false;
}

void TickPlayer()
{
    if (g_toggles.godMode) {
        SetPedGod(true);
        unsigned hp = 0;
        NATIVE(void, GET_CHAR_HEALTH, g_ped, &hp);
        if (hp < 200) NATIVE(void, SET_CHAR_HEALTH, g_ped, 200u);
    } else if (g_godPed) {
        SetPedGod(false);
    }

    if (g_toggles.neverWanted) {
        unsigned w = 0;
        NATIVE(void, STORE_WANTED_LEVEL, g_player, &w);
        if (w > 0) NATIVE(void, CLEAR_WANTED_LEVEL, g_player);
    }

    if (g_toggles.infiniteAmmo) {
        int weapon = 0;
        NATIVE(void, GET_CURRENT_CHAR_WEAPON, g_ped, &weapon);
        if (weapon > 0) {
            unsigned clip = 0, max = 0, have = 0;
            NATIVE(void, GET_MAX_AMMO_IN_CLIP, g_ped, weapon, &clip);
            if (clip > 0) {
                NATIVE(void, SET_AMMO_IN_CLIP, g_ped, weapon, clip);   // full magazine: no reloading
                NATIVE(void, GET_AMMO_IN_CHAR_WEAPON, g_ped, weapon, &have);
                NATIVE(bool, GET_MAX_AMMO, g_ped, weapon, &max);
                if (max > 0 && have < max) NATIVE(void, SET_CHAR_AMMO, g_ped, weapon, max);
            }
        }
    }
}

// Keys only count while the game window is in front and the menu is closed.
bool GameHasKeys()
{
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId() && !Menu::IsOpen();
}

bool Key(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

void SetCollision(int e, bool car, bool on)
{
    if (car) NATIVE(void, SET_CAR_COLLISION, e, on);
    else     NATIVE(void, SET_CHAR_COLLISION, e, on);
}

// Noclip: the player (or the vehicle they're in) is frozen with collision off, and moved every
// frame along the camera's direction. The position is kept here, not read back, so it can't drift.
void TickNoclip()
{
    static bool first = true, active = false, car = false;
    static int ent = 0;
    static float px, py, pz;
    static DWORD last = 0;
    int want = g_toggles.noclip ? (g_veh ? g_veh : g_ped) : 0;
    if (first) {                                       // a previous core may have left us frozen (hot reload)
        first = false;
        if (!want) { Freeze(g_ped, false, false); SetCollision(g_ped, false, true); }
    }
    if (g_tp.active) { active = false; return; }       // a teleport owns the position; pick it up afterwards
    if (active && (want != ent || !(car ? VehicleExists(ent) : NATIVE(bool, DOES_CHAR_EXIST, ent)))) {
        if (car ? VehicleExists(ent) : NATIVE(bool, DOES_CHAR_EXIST, ent)) { Freeze(ent, car, false); SetCollision(ent, car, true); }
        active = false;
    }
    if (!want) return;
    if (!active) {
        ent = want; car = want == g_veh;
        if (car) NATIVE(void, GET_CAR_COORDINATES, ent, &px, &py, &pz);
        else     NATIVE(void, GET_CHAR_COORDINATES, ent, &px, &py, &pz);
        Freeze(ent, car, true);
        SetCollision(ent, car, false);
        active = true;
        last = GetTickCount();
    }
    DWORD now = GetTickCount();
    float dt = std::min(now - last, 100ul) / 1000.0f;
    last = now;

    // GET_CAM_ROT takes three float pointers (pitch, roll, yaw), unlike GET_BLIP_COORDS' Vector3*.
    float rot[3] = {};
    int cam = 0;
    NATIVE(void, GET_GAME_CAM, &cam);
    if (cam) NATIVE(void, GET_CAM_ROT, cam, &rot[0], &rot[1], &rot[2]);
    else NATIVE(void, GET_CHAR_HEADING, g_ped, &rot[2]);
    float yaw = rot[2] * 3.14159265f / 180.0f, pitch = rot[0] * 3.14159265f / 180.0f;

    if (GameHasKeys()) {
        float fwd  = (Key('W') ? 1.0f : 0.0f) - (Key('S') ? 1.0f : 0.0f);
        float side = (Key('D') ? 1.0f : 0.0f) - (Key('A') ? 1.0f : 0.0f);
        float up   = (Key(VK_SPACE) ? 1.0f : 0.0f) - (Key(VK_CONTROL) ? 1.0f : 0.0f);
        float step = std::clamp(g_toggles.noclipSpeed, 1.0f, 100.0f) * (Key(VK_SHIFT) ? 4.0f : 1.0f) * dt;
        px += (-sinf(yaw) * cosf(pitch) * fwd + cosf(yaw) * side) * step;
        py += ( cosf(yaw) * cosf(pitch) * fwd + sinf(yaw) * side) * step;
        pz += (sinf(pitch) * fwd + up) * step;
    }
    PlaceEntity(ent, car, px, py, pz);
    if (car) NATIVE(void, SET_CAR_HEADING, ent, rot[2]);
    else     NATIVE(void, SET_CHAR_HEADING, ent, rot[2]);
}

// Game speed, and slow motion while aiming (right mouse button held, on foot).
void TickGameSpeed()
{
    static float applied = -1;
    float target = std::clamp(g_toggles.gameSpeed, 0.1f, 1.0f);
    if (g_toggles.aimSlowmo && !g_veh && GameHasKeys() && Key(VK_RBUTTON)) target = std::clamp(g_toggles.aimSpeed, 0.1f, 1.0f);
    if (fabsf(target - applied) < 0.001f) return;
    NATIVE(void, SET_TIME_SCALE, target);
    applied = target;
}

// Auto flip: on its roof and nearly stopped for a second.
void TickKeepClean()
{
    static DWORD last = 0;
    if (!g_toggles.keepClean || !g_veh || GetTickCount() - last < 1000) return;
    last = GetTickCount();
    float dirt = 0;
    NATIVE(void, GET_VEHICLE_DIRT_LEVEL, g_veh, &dirt);
    if (dirt > 0.0f) CleanVehicle();
}

// Headlight mode and brightness, for whatever vehicle the player is in. Applied when it changes,
// and again every second (missions and the game itself set lights too).
void TickLights()
{
    static int veh = 0, mode = 0;
    static float boost = 1.0f;
    static DWORD last = 0;
    if (!g_veh) { veh = 0; return; }
    bool custom = g_toggles.headlights != 0 || g_toggles.lightBoost != 1.0f;
    bool changed = veh != g_veh || mode != g_toggles.headlights || boost != g_toggles.lightBoost;
    if (!changed && (!custom || GetTickCount() - last < 1000)) return;
    if (!custom && veh == g_veh && mode == 0 && boost == 1.0f) return;
    last = GetTickCount();
    // Going back to normal on this car undoes ours once; a car we just got into is left alone.
    if (custom || veh == g_veh) {
        NATIVE(void, FORCE_CAR_LIGHTS, g_veh, g_toggles.headlights);
        NATIVE(void, SET_CAR_LIGHT_MULTIPLIER, g_veh, g_toggles.lightBoost);
    }
    veh = g_veh; mode = g_toggles.headlights; boost = g_toggles.lightBoost;
}

void TickAutoFlip()
{
    static DWORD since = 0;
    if (!g_toggles.autoFlip || !g_veh || !NATIVE(bool, IS_CAR_UPSIDEDOWN, g_veh)) { since = 0; return; }
    float speed = 0;
    NATIVE(void, GET_CAR_SPEED, g_veh, &speed);
    if (speed > 3.0f) { since = 0; return; }
    if (!since) since = GetTickCount();
    else if (GetTickCount() - since > 1000) { FlipVehicle(); since = 0; }
}

void TickVehicle()
{
    // Undo god mode on a car we left or when the toggle went off.
    if (g_godVeh && (g_godVeh != g_veh || !g_toggles.vehicleGod)) {
        SetVehicleGod(g_godVeh, false);
        g_godVeh = 0;
    }
    if (!g_veh) return;
    if (g_toggles.vehicleGod) {
        SetVehicleGod(g_veh, true);
        g_godVeh = g_veh;
    }
    if (g_toggles.vehicleGod || g_toggles.autoRepair) {
        unsigned body = 1000;
        NATIVE(void, GET_CAR_HEALTH, g_veh, &body);
        float engine = NATIVE(float, GET_ENGINE_HEALTH, g_veh);
        if (body < 1000 || engine < 1000.0f) NATIVE(void, FIX_CAR, g_veh);
    }
}

void TickSpawn()
{
    if (!g_spawn.active) return;
    if (!NATIVE(bool, HAS_MODEL_LOADED, g_spawn.model)) {
        if (GetTickCount() - g_spawn.since > 8000) {
            Log("Spawn: model %s (0x%08X) did not load in time", g_spawn.name, g_spawn.model);
            NATIVE(void, MARK_MODEL_AS_NO_LONGER_NEEDED, g_spawn.model);
            Features::NotifyPush(T("The vehicle took too long to load - try again"));
            g_spawn.active = false;
        } else {
            NATIVE(void, REQUEST_MODEL, g_spawn.model);
        }
        return;
    }
    g_spawn.active = false;

    float x = 0, y = 0, z = 0, heading = 0;
    NATIVE(void, GET_CHAR_COORDINATES, g_ped, &x, &y, &z);
    NATIVE(void, GET_CHAR_HEADING, g_ped, &heading);
    // In front of the player (inside: right where they stand; IV headings are degrees, 0 = north).
    float dist = g_spawn.inside ? (g_veh ? 6.0f : 0.0f) : 5.0f;
    float rad = heading * 3.14159265f / 180.0f;
    float sx = x - sinf(rad) * dist, sy = y + cosf(rad) * dist;

    if (g_spawn.inside && g_veh) {
        NATIVE(void, WARP_CHAR_FROM_CAR_TO_COORD, g_ped, x, y, z);   // out of the old one first
    }
    int car = 0;
    NATIVE(void, CREATE_CAR, g_spawn.model, sx, sy, z + 0.5f, &car, true);
    NATIVE(void, MARK_MODEL_AS_NO_LONGER_NEEDED, g_spawn.model);
    if (!VehicleExists(car)) {
        Log("Spawn: CREATE_CAR returned %d for %s", car, g_spawn.name);
        Features::NotifyPush(T("The game refused to spawn that vehicle"));
        return;
    }
    NATIVE(void, SET_CAR_HEADING, car, heading);
    NATIVE(void, SET_CAR_ON_GROUND_PROPERLY, car);
    if (g_spawn.inside) NATIVE(void, WARP_CHAR_INTO_CAR, g_ped, car);
    Log("Spawn: %s -> vehicle %d at %.1f %.1f %.1f", g_spawn.name, car, sx, sy, z);
    NATIVE(void, MARK_CAR_AS_NO_LONGER_NEEDED, &car);   // the game may clean it up once you leave it
    RefreshVehicle();
}

} // namespace

int PlayerPed() { return g_ped; }
int PlayerIndex() { return g_player; }
int PlayerVehicle() { return g_veh; }

bool CharPosition(int ped, float* out)
{
    if (NATIVE(bool, IS_CHAR_IN_ANY_CAR, ped)) {
        int car = 0;
        NATIVE(void, GET_CAR_CHAR_IS_USING, ped, &car);
        if (car && NATIVE(bool, DOES_VEHICLE_EXIST, car)) {
            NATIVE(void, GET_CAR_COORDINATES, car, &out[0], &out[1], &out[2]);
            return true;
        }
    }
    NATIVE(void, GET_CHAR_COORDINATES, ped, &out[0], &out[1], &out[2]);
    return false;
}
void CollectPeds(std::vector<int>& out)
{
    out.clear();
    int me = g_ped;
    std::set<int> seen;
    auto add = [&](int ped) {
        if (ped && ped != me && seen.insert(ped).second && NATIVE(bool, DOES_CHAR_EXIST, ped)) out.push_back(ped);
    };
    if (Mem::Pool* pool = Mem::PedPool())
        for (int i = 0; i < pool->size; ++i)
            if (Mem::PoolSlot(pool, i)) add(Mem::PoolHandle(pool, i));
    if (Mem::Pool* vp = Mem::VehiclePool())
        for (int i = 0; i < vp->size; ++i) {
            if (!Mem::PoolSlot(vp, i)) continue;
            int car = Mem::PoolHandle(vp, i);
            if (!NATIVE(bool, DOES_VEHICLE_EXIST, car)) continue;
            int drv = 0;
            NATIVE(void, GET_DRIVER_OF_CAR, car, &drv);
            if (drv && !seen.count(drv)) {
                static int logged = 0;
                if (logged < 5) {
                    ++logged;
                    Mem::Pool* pp = Mem::PedPool();
                    int slot = drv >> 8;
                    Log("Ped list: driver %d of vehicle %d wasn't in the ped pool scan (slot %d, flags byte 0x%02X, pool size %d)",
                        drv, car, slot, pp && slot < pp->size ? pp->flags[slot] : -1, pp ? pp->size : 0);
                }
            }
            add(drv);
            unsigned seats = 0;
            NATIVE(void, GET_MAXIMUM_NUMBER_OF_PASSENGERS, car, &seats);
            for (unsigned s = 0; s < seats && s < 8; ++s) {
                if (NATIVE(bool, IS_CAR_PASSENGER_SEAT_FREE, car, s)) continue;
                int p = 0;
                NATIVE(void, GET_CHAR_IN_CAR_PASSENGER_SEAT, car, s, &p);
                add(p);
            }
        }
}

bool IsCop(int ped)
{
    unsigned type = 0;
    NATIVE(void, GET_PED_TYPE, ped, &type);
    if (type == 6) return true;
    static uint32_t models[12];
    static int count = 0;
    if (!count) {
        const char* names[] = { "M_Y_COP", "M_M_FATCOP_01", "M_Y_COP_TRAFFIC", "M_Y_STROOPER", "M_Y_SWAT",
                                "M_M_FBI", "M_Y_NHELIPILOT" };
        for (const char* n : names) models[count++] = NATIVE(uint32_t, GET_HASH_KEY, (char*)n);
    }
    uint32_t m = 0;
    NATIVE(void, GET_CHAR_MODEL, ped, &m);
    for (int i = 0; i < count; ++i)
        if (m == models[i]) return true;
    return NATIVE(bool, IS_CHAR_IN_ANY_POLICE_VEHICLE, ped);
}

bool GameFocused() { return GameHasKeys(); }

void FullHealth(){ if (g_ped) NATIVE(void, SET_CHAR_HEALTH, g_ped, 200u); }

void FullArmour()
{
    if (!g_ped) return;
    unsigned ar = 0;
    NATIVE(void, GET_CHAR_ARMOUR, g_ped, &ar);
    if (ar < 100) NATIVE(void, ADD_ARMOUR_TO_CHAR, g_ped, 100u - ar);
}

void SetWanted(int stars)
{
    if (g_player < 0) return;
    stars = std::clamp(stars, 0, 6);
    g_toggles.frozenWanted = stars;                  // a frozen level follows the pick
    if (stars == 0) { NATIVE(void, CLEAR_WANTED_LEVEL, g_player); return; }
    NATIVE(void, ALTER_WANTED_LEVEL, g_player, (unsigned)stars);
    NATIVE(void, APPLY_WANTED_LEVEL_CHANGE_NOW, g_player);
}

void PlaceEntity(int e, bool car, float x, float y, float z)
{
    if (car) NATIVE(void, SET_CAR_COORDINATES, e, x, y, z);
    else     NATIVE(void, SET_CHAR_COORDINATES, e, x, y, z);
}

void Freeze(int e, bool car, bool on)
{
    if (car) NATIVE(void, FREEZE_CAR_POSITION, e, on);
    else     NATIVE(void, FREEZE_CHAR_POSITION, e, on);
}

void FinishTeleport(float z, const char* note)
{
    PlaceEntity(g_tp.entity, g_tp.car, g_tp.x, g_tp.y, z);
    if (g_tp.heading >= 0) {
        if (g_tp.car) NATIVE(void, SET_CAR_HEADING, g_tp.entity, g_tp.heading);
        else          NATIVE(void, SET_CHAR_HEADING, g_tp.entity, g_tp.heading);
    }
    Freeze(g_tp.entity, g_tp.car, false);
    g_tp.active = false;
    Log("Teleport: %.1f %.1f -> z %.1f after %d frames%s", g_tp.x, g_tp.y, z, g_tp.frames, note);
    if (g_tp.done) Features::NotifyPush(T(g_tp.done));
}

void StartTeleport(float x, float y, float z, bool exactZ, float heading, const char* done)
{
    g_tp = PendingTeleport{};
    g_tp.active = true;
    g_tp.x = x; g_tp.y = y; g_tp.z = z; g_tp.exactZ = exactZ; g_tp.heading = heading; g_tp.done = done;
    g_tp.car = g_veh != 0;
    g_tp.entity = g_tp.car ? g_veh : g_ped;
    g_tp.since = GetTickCount();
    Freeze(g_tp.entity, g_tp.car, true);
    PlaceEntity(g_tp.entity, g_tp.car, x, y, exactZ ? z : 200.0f);   // high up while the ground loads
}

void StartTeleportTo(float x, float y, float z, bool exactZ, const char* done)
{
    if (g_tp.active || !g_ped) return;
    StartTeleport(x, y, z, exactZ, -1, done);
}

void TickTeleport()
{
    if (!g_tp.active) return;
    bool exists = g_tp.car ? VehicleExists(g_tp.entity) : NATIVE(bool, DOES_CHAR_EXIST, g_tp.entity);
    if (!exists) { g_tp.active = false; return; }
    ++g_tp.frames;
    NATIVE(void, REQUEST_COLLISION_AT_POSN, g_tp.x, g_tp.y, g_tp.exactZ ? g_tp.z : 200.0f);
    if (g_tp.frames == 2) NATIVE(void, LOAD_ALL_OBJECTS_NOW);   // stream the area in right away (one short hitch)
    if (g_tp.exactZ) {
        float below = 0;
        NATIVE(void, GET_GROUND_Z_FOR_3D_COORD, g_tp.x, g_tp.y, g_tp.z + 2.0f, &below);
        bool timedOut = GetTickCount() - g_tp.since > 4000;
        if (below == 0.0f && !timedOut) return;            // not loaded yet
        FinishTeleport(g_tp.z, timedOut ? " (area never reported loaded)" : "");
        return;
    }
    float ground = 0;
    for (float from : { 1000.0f, 400.0f, 150.0f }) {
        float z = 0;
        NATIVE(void, GET_GROUND_Z_FOR_3D_COORD, g_tp.x, g_tp.y, from, &z);
        if (z != 0.0f) { ground = z; break; }
    }
    // Open water has no ground: after a second without any, land on the water surface instead of
    // waiting for the timeout. Only the written height is trusted (it stays at the marker if the
    // native doesn't exist or finds no water).
    DWORD waited = GetTickCount() - g_tp.since;
    float water = -1000.0f;
    if (ground == 0.0f && waited > 1000) NATIVE(bool, GET_WATER_HEIGHT, g_tp.x, g_tp.y, 200.0f, &water);
    bool onWater = water > -50.0f && water < 100.0f;
    bool timedOut = waited > 4000;
    if (ground == 0.0f && !onWater && !timedOut) return;
    float z = ground != 0.0f ? ground + 1.0f : onWater ? water + 0.5f : 1.0f;
    FinishTeleport(z, ground != 0.0f ? "" : onWater ? " (on water)" : " (no ground found)");
}

// Time and weather holds. Turning a hold on keeps what the game shows at that moment; on the
// first tick (game start, hot reload) the saved time/weather is used instead.
// Traffic and people. The multipliers only last a frame, so they're set every tick while any is
// below 1, and once more at 1 when they go back to normal.
void TickDensity()
{
    static bool active = false;
    float t = std::clamp(g_toggles.trafficDensity, 0.0f, 1.0f), p = std::clamp(g_toggles.pedDensity, 0.0f, 1.0f),
          k = std::clamp(g_toggles.parkedDensity, 0.0f, 1.0f);
    bool on = t < 1.0f || p < 1.0f || k < 1.0f;
    if (!on && !active) return;
    NATIVE(void, SET_RANDOM_CAR_DENSITY_MULTIPLIER, t);
    NATIVE(void, SET_PARKED_CAR_DENSITY_MULTIPLIER, k);
    NATIVE(void, SET_PED_DENSITY_MULTIPLIER, p);
    NATIVE(void, SET_SCENARIO_PED_DENSITY_MULTIPLIER, p, p);
    active = on;
}

void TickWorld(LiveState& live)
{
    // Hide HUD / radar: re-applied every second while on (cutscenes and missions switch them back).
    static int hudApplied = -1, radarApplied = -1;
    static DWORD lastHud = 0;
    bool hudDue = GetTickCount() - lastHud > 1000;
    if (hudDue) lastHud = GetTickCount();
    if ((hudApplied == -1 && g_toggles.hideHud) || (hudApplied != -1 && hudApplied != (int)g_toggles.hideHud) || (hudDue && g_toggles.hideHud)) {
        NATIVE(void, DISPLAY_HUD, !g_toggles.hideHud);
        hudApplied = g_toggles.hideHud;
    }
    if ((radarApplied == -1 && g_toggles.hideRadar) || (radarApplied != -1 && radarApplied != (int)g_toggles.hideRadar) || (hudDue && g_toggles.hideRadar)) {
        NATIVE(void, DISPLAY_RADAR, !g_toggles.hideRadar);
        radarApplied = g_toggles.hideRadar;
    }
    TickDensity();
    static bool first = true, wasFrozen = false, wasLocked = false;
    int h = 0, m = 0, w = -1;
    NATIVE(void, GET_TIME_OF_DAY, &h, &m);
    NATIVE(void, GET_CURRENT_WEATHER, &w);

    if (g_toggles.freezeTime) {
        if (!wasFrozen && !first) { g_toggles.frozenHour = h; g_toggles.frozenMinute = m; }
        if (h != g_toggles.frozenHour || m != g_toggles.frozenMinute) {
            NATIVE(void, SET_TIME_OF_DAY, g_toggles.frozenHour, g_toggles.frozenMinute);
            h = g_toggles.frozenHour; m = g_toggles.frozenMinute;
        }
    }
    if (g_toggles.lockWeather) {
        if (!wasLocked && !first && w >= 0) g_toggles.lockedWeather = w;
        if (w != g_toggles.lockedWeather) { NATIVE(void, FORCE_WEATHER_NOW, g_toggles.lockedWeather); w = g_toggles.lockedWeather; }
    } else if (wasLocked) {
        NATIVE(void, RELEASE_WEATHER);
    }
    wasFrozen = g_toggles.freezeTime;
    wasLocked = g_toggles.lockWeather;
    first = false;
    live.hour = h; live.minute = m; live.weather = w;
}

void RepairVehicle() { if (VehicleExists(g_veh)) NATIVE(void, FIX_CAR, g_veh); }

void FlipVehicle()
{
    if (!VehicleExists(g_veh)) return;
    float heading = 0;
    NATIVE(void, GET_CAR_HEADING, g_veh, &heading);
    NATIVE(void, SET_CAR_HEADING, g_veh, heading);   // resets pitch and roll
    NATIVE(void, SET_CAR_ON_GROUND_PROPERLY, g_veh);
}

// The waypoint is the blip with icon 8 (BlipIcon.Misc_Waypoint). DOES_BLIP_EXIST is not checked:
// a blip counts when it has coordinates. The game removes the waypoint when you arrive.
bool FindWaypoint(float* v)
{
    v[0] = v[1] = v[2] = 0;
    int blip = NATIVE(int, GET_FIRST_BLIP_INFO_ID, 8);
    if (!blip) return false;
    NATIVE(void, GET_BLIP_COORDS, blip, v);
    return v[0] != 0.0f || v[1] != 0.0f;
}

const WeatherEntry kWeathers[] = {
    { 0, "Extra sunny" }, { 1, "Sunny" }, { 2, "Sunny and windy" }, { 3, "Cloudy" },
    { 4, "Rain" }, { 5, "Drizzle" }, { 6, "Fog" }, { 7, "Thunderstorm" },
};
const int kWeatherCount = sizeof(kWeathers) / sizeof(kWeathers[0]);

void TeleportToWaypoint()
{
    if (g_tp.active) return;
    float v[4] = {};
    if (!FindWaypoint(v)) { Features::NotifyPush(T("Set a waypoint on the map first")); return; }
    StartTeleport(v[0], v[1], 0, false, -1, "Teleported to the waypoint");
}

void TeleportTo(float x, float y, float z, bool exactZ, float heading)
{
    if (g_tp.active || !g_ped) return;
    StartTeleport(x, y, z, exactZ, heading, "Teleported");
}

// Islands. From the decompiled main.sco: once a second it compares GET_MAP_AREA_FROM_COORDS with
// stat 363 and gives 6 stars for an area above it; the police roadblocks (ambpolrdblk) read the same
// stat; and the bridge road nodes are switched off until it's high enough. The story's unlock does
// SET_INT_STAT(363, n) and then puts the roads back - the boxes below are main.sco's own list.
// The stat is saved with the game, like the story's unlock. (The Key to the City achievement is a
// separate script call, so it isn't awarded.)
namespace {
const float kBridgeRoads[][6] = {
    { 324.3988f, 1772.7960f, 15.9071f, 326.3988f, 1774.7960f, 17.9071f },
    { 324.7227f, 1790.9030f, 15.8993f, 326.7227f, 1792.9040f, 17.8993f },
    { -250.7672f, 1574.4190f, 18.4640f, -248.7672f, 1576.4190f, 20.4640f },
    { -250.6063f, 1586.1820f, 18.4700f, -248.6063f, 1588.1810f, 20.4700f },
    { 406.4779f, 1019.0810f, 24.9964f, 408.4779f, 1021.0810f, 26.9964f },
    { 405.8909f, 1002.0760f, 24.9971f, 407.8909f, 1004.0760f, 26.9971f },
    { 343.9310f, 1001.8830f, 24.9933f, 345.9310f, 1003.8830f, 26.9933f },
    { 343.6741f, 1018.3430f, 24.9958f, 345.6741f, 1020.3430f, 26.9958f },
    { 186.7366f, 1004.1820f, 12.7606f, 188.7366f, 1006.1820f, 14.7606f },
    { 186.2808f, 1016.2030f, 12.7632f, 188.2808f, 1018.2030f, 14.7632f },
    { 57.1442f, 1022.7430f, 12.7519f, 59.1442f, 1024.7430f, 14.7519f },
    { 62.0351f, 998.4899f, 12.6632f, 64.0351f, 1000.4900f, 14.6632f },
    { 534.5321f, 926.0340f, 18.8255f, 536.5321f, 928.0340f, 20.8255f },
    { 566.8470f, 1052.6240f, 19.2183f, 568.8470f, 1054.6240f, 21.2183f },
    { 563.9389f, 863.3044f, 18.9432f, 565.9389f, 865.3044f, 20.9432f },
    { 536.4974f, 1063.3260f, 18.9753f, 538.4974f, 1065.3260f, 20.9753f },
    { 359.1531f, 1001.0110f, 23.9971f, 363.1531f, 1005.0110f, 27.9971f },
    { 359.1002f, 1017.7310f, 23.9931f, 363.1002f, 1021.7310f, 27.9931f },
    { 922.8687f, 258.4485f, 41.7410f, 924.8687f, 260.4485f, 43.7410f },
    { 933.1332f, 270.8521f, 42.6510f, 935.1332f, 272.8521f, 44.6510f },
    { 58.3213f, 266.2788f, 13.1656f, 60.3213f, 268.2788f, 15.1656f },
    { 58.1426f, 254.3634f, 13.1500f, 60.1426f, 256.3634f, 15.1500f },
    { 918.4953f, 257.8720f, 41.4656f, 920.4953f, 259.8720f, 43.4656f },
    { 1079.1920f, 295.2245f, 29.0265f, 1081.1920f, 297.2245f, 31.0265f },
    { 1040.8970f, 211.8671f, 29.4407f, 1042.8970f, 213.8671f, 31.4407f },
    { 1255.3800f, 276.2214f, 29.0383f, 1257.3800f, 278.2214f, 31.0383f },
    { 1032.0000f, 256.5693f, 45.9309f, 1034.0000f, 258.5693f, 47.9309f },
    { 939.2161f, 271.2292f, 43.1650f, 941.2161f, 273.2292f, 45.1650f },
    { 1101.0000f, 244.0000f, 38.0000f, 1143.0000f, 264.0000f, 50.0000f },
    { 1242.2500f, 283.7216f, 28.7348f, 1246.2500f, 287.7216f, 32.7348f },
    { 1250.7760f, 286.3123f, 28.0445f, 1254.7760f, 290.3123f, 32.0440f },
    { 948.1946f, 263.8566f, 29.1478f, 1243.5090f, 266.2313f, 46.8571f },
    { 939.6550f, 252.2502f, 38.1398f, 1128.3470f, 261.7325f, 45.9360f },
    { 1126.3470f, 259.7325f, 38.1398f, 1130.3470f, 264.7325f, 42.1398f },
    { 1109.4260f, 236.3315f, 39.3171f, 1113.4260f, 240.3315f, 43.3171f },
    { 1098.0790f, 235.7687f, 39.9848f, 1102.0790f, 239.7687f, 43.9848f },
    { 893.4251f, -416.4387f, 35.2970f, 895.4252f, -414.4387f, 37.2970f },
    { 904.7249f, -401.8091f, 35.5112f, 906.7249f, -399.8091f, 37.5112f },
    { 151.2619f, -415.1043f, 12.7970f, 153.2619f, -413.1043f, 14.7970f },
    { 151.2308f, -403.2704f, 12.8004f, 153.2308f, -401.2704f, 14.8004f },
    { 893.4323f, -401.5134f, 35.2968f, 895.4323f, -399.5134f, 37.2968f },
    { 893.5333f, -416.2766f, 35.2941f, 895.5333f, -414.2766f, 37.2941f },
    { 169.1912f, -417.1133f, 12.8019f, 171.1912f, -415.1133f, 14.8019f },
    { 163.6186f, -401.3351f, 12.7867f, 165.6186f, -399.3351f, 14.7867f },
    { 1006.6330f, -371.5109f, 18.0386f, 1008.6330f, -369.5109f, 21.0386f },
    { 1001.9170f, -372.5075f, 18.6805f, 1003.9170f, -370.5075f, 21.6805f },
    { 1148.8940f, -311.5086f, 36.6133f, 1150.8940f, -309.5086f, 39.6133f },
    { 1136.6020f, -318.0187f, 36.8221f, 1138.6020f, -316.0187f, 39.8221f },
    { 864.8438f, -420.0366f, 34.9754f, 872.8438f, -412.0366f, 38.9754f },
    { 1140.6430f, -332.6859f, 35.8139f, 1148.6430f, -324.6859f, 39.8139f },
    { 1038.2680f, -424.7267f, 16.2177f, 1040.2680f, -422.7267f, 18.2177f },
    { 904.7388f, -420.0270f, 35.3509f, 906.7388f, -418.0270f, 37.3509f },
    { -890.1273f, 1156.2480f, 16.0028f, -888.1273f, 1158.2480f, 18.0028f },
    { -889.6025f, 1167.9580f, 16.0068f, -887.6025f, 1169.9580f, 18.0068f },
    { -665.2751f, 1171.3170f, 17.4766f, -663.2751f, 1173.3170f, 19.4766f },
    { -664.7156f, 1159.9680f, 17.5748f, -662.7156f, 1161.9680f, 19.5748f },
    { -394.8517f, 331.0164f, 12.0720f, -392.8517f, 333.0164f, 14.0720f },
    { -957.7452f, 778.2900f, 2.3316f, -955.7452f, 780.2900f, 4.3316f },
    { -945.6961f, 774.6830f, 1.5573f, -943.6961f, 776.6830f, 3.5573f },
    { -946.1715f, 780.3904f, 1.6094f, -944.1715f, 782.3903f, 3.6094f },
};
}

void OpenIslands()
{
    if (NATIVE(int, GET_CURRENT_EPISODE) != 0) return;
    NATIVE(void, SET_INT_STAT, 363, kIslandCount);
    for (const auto& b : kBridgeRoads) NATIVE(void, SWITCH_ROADS_BACK_TO_ORIGINAL, b[0], b[1], b[2], b[3], b[4], b[5]);
    Log("Islands: stat 363 -> %d, %d bridge road areas back on", kIslandCount, (int)(sizeof(kBridgeRoads) / sizeof(kBridgeRoads[0])));
}

void SetTime(int hour, int minute)
{
    NATIVE(void, SET_TIME_OF_DAY, hour, minute);
    g_toggles.frozenHour = hour;                                  // a frozen clock stays at the new time
    g_toggles.frozenMinute = minute;
}

void SetWeather(int id)
{
    NATIVE(void, FORCE_WEATHER_NOW, id);
    g_toggles.lockedWeather = id;                                 // a locked weather follows the pick
}

const char* const kWeaponCategories[] = { "Melee", "Handguns", "Shotguns", "SMGs", "Rifles", "Sniper rifles", "Heavy", "Thrown", "Special" };

// Ids from ScriptHookDotNet's GTA.Weapon enum. 19 (flamethrower) and 20 (minigun) exist as ids
// but not as usable weapons, so they're left out.
const WeaponEntry kWeapons[] = {
    { 1, "Baseball bat", kMelee, -1 }, { 3, "Knife", kMelee, -1 }, { 2, "Pool cue", kMelee, 0 }, { 24, "Pool cue", kMelee, 1 },
    { 7, "Pistol", kHandgun, -1 }, { 9, "Combat pistol", kHandgun, -1 }, { 27, "Automatic 9mm", kHandgun, 1 }, { 29, ".44 pistol", kHandgun, 2 },
    { 10, "Pump shotgun", kShotgun, -1 }, { 11, "Combat shotgun", kShotgun, -1 }, { 22, "Assault shotgun", kShotgun, 1 },
    { 26, "Sawn-off shotgun", kShotgun, 1 }, { 31, "Automatic shotgun", kShotgun, 2 }, { 30, "Explosive shotgun", kShotgun, 2 },
    { 12, "Micro SMG", kSMG, -1 }, { 13, "SMG", kSMG, -1 }, { 32, "Assault SMG", kSMG, 2 }, { 33, "Gold SMG", kSMG, 2 },
    { 14, "Assault rifle", kRifle, -1 }, { 15, "Carbine rifle", kRifle, -1 }, { 34, "Advanced MG", kRifle, 2 },
    { 16, "Sniper rifle", kSniper, -1 }, { 17, "Combat sniper", kSniper, -1 }, { 35, "Advanced sniper", kSniper, 2 },
    { 18, "Rocket launcher", kHeavy, -1 }, { 21, "Grenade launcher", kHeavy, 1 }, { 21, "Grenade launcher", kHeavy, 2 },
    { 4, "Grenades", kThrown, -1 }, { 5, "Molotov cocktails", kThrown, -1 }, { 28, "Pipe bombs", kThrown, 1 }, { 36, "Sticky bombs", kThrown, 2 },
    { 41, "Parachute", kSpecial, 2 },
};
const int kWeaponCount = sizeof(kWeapons) / sizeof(kWeapons[0]);

void GiveWeapon(int id, bool select)
{
    if (!g_ped) return;
    int ammo = id == 4 || id == 5 || id == 28 || id == 36 ? 25 : id == 41 ? 1 : 9999;   // the game caps it
    NATIVE(void, GIVE_WEAPON_TO_CHAR, g_ped, id, ammo, false);
    if (select) NATIVE(void, SET_CURRENT_CHAR_WEAPON, g_ped, id, true);
}

void GivePack(int pack)
{
    static const int gangster[] = { 1, 7, 12, 10, 14, 17, 5 };
    static const int military[] = { 3, 9, 11, 13, 15, 16, 18, 4 };
    if (pack == 0) for (int w : gangster) GiveWeapon(w, false);
    else           for (int w : military) GiveWeapon(w, false);
}

void RemoveAllWeapons() { if (g_ped) NATIVE(void, REMOVE_ALL_CHAR_WEAPONS, g_ped); }

void RefillAmmo()
{
    if (!g_ped) return;
    for (int i = 0; i < kWeaponCount; ++i) {
        int w = kWeapons[i].id;
        if (!NATIVE(bool, HAS_CHAR_GOT_WEAPON, g_ped, w)) continue;
        unsigned max = 0;
        NATIVE(bool, GET_MAX_AMMO, g_ped, w, &max);
        if (max > 0) NATIVE(void, SET_CHAR_AMMO, g_ped, w, max);
    }
}

void SetMoney(int amount)
{
    amount = std::clamp(amount, 0, kMaxMoney);
    int cur = 0;
    NATIVE(void, STORE_SCORE, g_player, &cur);
    if (amount != cur) NATIVE(void, ADD_SCORE, g_player, amount - cur);
}

void BoostVehicle()
{
    if (!VehicleExists(g_veh)) return;
    float speed = 0;
    NATIVE(void, GET_CAR_SPEED, g_veh, &speed);
    NATIVE(void, SET_CAR_FORWARD_SPEED, g_veh, speed + 20.0f);   // m/s, about +70 km/h
}

void BoostVehicleHold()
{
    if (!VehicleExists(g_veh)) return;
    float speed = 0;
    NATIVE(void, GET_CAR_SPEED, g_veh, &speed);
    const float kMax = 80.0f;                                    // m/s, about 290 km/h
    if (speed < kMax) NATIVE(void, SET_CAR_FORWARD_SPEED, g_veh, std::min(speed + 3.0f, kMax));
}

void SetCarColour(int slot, int colour)
{
    if (!VehicleExists(g_veh)) return;
    int c[4] = {};
    NATIVE(void, GET_CAR_COLOURS, g_veh, &c[0], &c[1]);
    NATIVE(void, GET_EXTRA_CAR_COLOURS, g_veh, &c[2], &c[3]);
    c[std::clamp(slot, 0, 3)] = colour;
    if (slot < 2) NATIVE(void, CHANGE_CAR_COLOUR, g_veh, c[0], c[1]);
    else NATIVE(void, SET_EXTRA_CAR_COLOURS, g_veh, c[2], c[3]);
}

void Ragdoll()
{
    if (!g_ped || g_veh) return;
    // As the story does (ray4.sco): 4 seconds, then the player gets up by himself.
    NATIVE(void, UNLOCK_RAGDOLL, g_ped, true);
    NATIVE(void, SWITCH_PED_TO_RAGDOLL, g_ped, 0, 4000, true, true, true, false);
}

// Drunk, as after a night out in the story (go_on_date.sco): the swaying drunk camera, and on foot
// the stumbling walk - a ragdoll running NaturalMotion's drunk behaviour (message 79) that the
// player steers (GIVE_PLAYER_RAGDOLL_CONTROL). One ragdoll lasts at most ~65 s and ends when he
// falls, so it's started again whenever it ends. Not saved: the game always starts sober.
namespace {
void StartDrunkWalk()
{
    NATIVE(void, SWITCH_PED_TO_RAGDOLL, g_ped, 0, 65000, true, true, true, false);
    NATIVE(void, CREATE_NM_MESSAGE, true, 79);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 89, 8.7f);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 98, 0.6f);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 81, 8.4f);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 82, 0.7f);
    NATIVE(void, SET_NM_MESSAGE_INT, 85, 65535);
    NATIVE(void, SET_NM_MESSAGE_BOOL, 95, true);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 101, 0.8f);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 102, 999.0f);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 84, 1.4f);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 83, 1.95f);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 94, 1.0f);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 110, 0.0f);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 111, 0.1f);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 112, 0.1f);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 108, 0.0f);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 113, 0.6f);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 109, 0.2f);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 91, 0.1f);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 93, 0.1f);
    NATIVE(void, SET_NM_MESSAGE_FLOAT, 106, -0.3f);
    NATIVE(void, SEND_NM_MESSAGE, g_ped);
    NATIVE(void, GIVE_PLAYER_RAGDOLL_CONTROL, g_player, true);
}

void StopDrunkWalk()
{
    if (!NATIVE(bool, IS_PED_RAGDOLL, g_ped)) return;
    NATIVE(void, CREATE_NM_MESSAGE, false, 79);
    NATIVE(void, SEND_NM_MESSAGE, g_ped);
    NATIVE(void, SWITCH_PED_TO_ANIMATED, g_ped, false);
}
}

void TickDrunk()
{
    static bool was = false, walking = false;
    static float camLevel = -1;
    static DWORD camAt = 0, walkEnded = 0;
    DWORD now = GetTickCount();
    bool on = g_toggles.drunk && g_ped && !NATIVE(bool, IS_CHAR_DEAD, g_ped);
    float level = std::clamp(g_toggles.drunkLevel, 0.1f, 1.0f);
    if (on) {
        // The drunk camera wears off by itself (the date sets 2-5 minutes): renewed every minute.
        if (!was || level != camLevel || now - camAt > 60000) {
            int cam = 0;
            NATIVE(void, GET_ROOT_CAM, &cam);
            NATIVE(void, SET_DRUNK_CAM, cam, level, 120000);
            camLevel = level;
            camAt = now;
        }
        if (!was) { NATIVE(void, SET_PED_IS_DRUNK, g_ped, true); Log("Drunk: on (camera %.2f)", level); }
        bool ragdoll = NATIVE(bool, IS_PED_RAGDOLL, g_ped);
        if (walking && !ragdoll) { walking = false; walkEnded = now; }
        // On foot: stumble again half a second after the last stumble ended (fell over, got up).
        if (g_toggles.drunkWalk && !g_veh && !walking && !ragdoll && now - walkEnded > 500 &&
            !NATIVE(bool, IS_CHAR_INJURED, g_ped) && !NATIVE(bool, IS_CHAR_IN_WATER, g_ped)) {
            StartDrunkWalk();
            walking = true;
        }
        if (walking && (!g_toggles.drunkWalk || g_veh)) { StopDrunkWalk(); walking = false; }
    } else if (was) {
        int cam = 0;
        NATIVE(void, GET_ROOT_CAM, &cam);
        NATIVE(void, SET_DRUNK_CAM, cam, 0.0f, 0);
        if (g_ped) {
            NATIVE(void, SET_PED_IS_DRUNK, g_ped, false);
            if (walking) StopDrunkWalk();
            NATIVE(void, GIVE_PLAYER_RAGDOLL_CONTROL, g_player, false);
        }
        walking = false;
        camLevel = -1;
        Log("Drunk: off");
    }
    was = on;
}

void EnterNearestVehicle()
{
    if (!g_ped || g_veh) return;
    float x, y, z;
    NATIVE(void, GET_CHAR_COORDINATES, g_ped, &x, &y, &z);
    int v = NATIVE(int, GET_CLOSEST_CAR, x, y, z, 50.0f, 0, 70);   // flags as drunk.sco
    if (!VehicleExists(v) || NATIVE(bool, IS_CAR_DEAD, v)) { Features::NotifyPush(T("No vehicle nearby")); return; }
    int driver = 0;
    NATIVE(void, GET_DRIVER_OF_CAR, v, &driver);
    if (driver && driver != g_ped && NATIVE(bool, DOES_CHAR_EXIST, driver)) {
        // Put the driver on the pavement beside the car first: the seat is ours.
        float dx, dy, dz;
        NATIVE(void, GET_OFFSET_FROM_CAR_IN_WORLD_COORDS, v, -2.5f, 0.0f, 0.0f, &dx, &dy, &dz);
        NATIVE(void, WARP_CHAR_FROM_CAR_TO_COORD, driver, dx, dy, dz);
    }
    NATIVE(void, WARP_CHAR_INTO_CAR, g_ped, v);
    RefreshVehicle();
    Log("Nearest vehicle: %d (driver %d) -> in it: %d", v, driver, g_veh == v);
}

void SetDoors(bool open)
{
    if (!VehicleExists(g_veh)) return;
    for (int d = 0; d < 6; ++d) {            // 0-3 doors, 4 bonnet, 5 boot
        if (open) NATIVE(void, OPEN_CAR_DOOR, g_veh, d);
        else NATIVE(void, SHUT_CAR_DOOR, g_veh, d);
    }
}

void SetTyres(bool burst)
{
    if (!VehicleExists(g_veh)) return;
    if (burst) NATIVE(void, SET_CAN_BURST_CAR_TYRES, g_veh, true);   // Indestructible vehicle turns this off
    for (int t = 0; t < 6; ++t) {            // front, middle (6 wheels), rear
        if (burst) NATIVE(void, BURST_CAR_TYRE, g_veh, t);
        else NATIVE(void, FIX_CAR_TYRE, g_veh, t);
    }
}

void LockVehicle(bool locked)
{
    if (!VehicleExists(g_veh)) return;
    NATIVE(void, LOCK_CAR_DOORS, g_veh, locked ? 2 : 1);
}

void ClearArea(int what)
{
    if (!g_ped) return;
    float x, y, z;
    NATIVE(void, GET_CHAR_COORDINATES, g_ped, &x, &y, &z);
    const float r = 80.0f;                   // as physicstestbed.sco
    if (what == kClearCars) NATIVE(void, CLEAR_AREA_OF_CARS, x, y, z, r);
    else if (what == kClearPeople) NATIVE(void, CLEAR_AREA_OF_CHARS, x, y, z, r);
    else NATIVE(void, CLEAR_AREA_OF_COPS, x, y, z, r);
    RefreshVehicle();
    Log("Clear area %d at %.0f %.0f %.0f (still in a vehicle: %d)", what, x, y, z, g_veh != 0);
}

void CleanVehicle()
{
    if (!VehicleExists(g_veh)) return;
    NATIVE(void, SET_VEHICLE_DIRT_LEVEL, g_veh, 0.0f);    // what the car wash does
    NATIVE(void, WASH_VEHICLE_TEXTURES, g_veh, 255);
}

const std::vector<CarColour>& CarPalette()
{
    static std::vector<CarColour> pal;
    static bool loaded = false;
    if (loaded) return pal;
    loaded = true;
    FILE* f = fopen((GameDir() + "common\\data\\carcols.dat").c_str(), "r");
    if (!f) { Log("carcols.dat not found - no colour chips"); return pal; }
    char line[256];
    bool inCol = false;
    while (fgets(line, sizeof(line), f)) {
        if (char* h = strchr(line, '#')) *h = 0;
        char word[16] = "";
        sscanf(line, "%15s", word);
        if (!inCol) { inCol = strcmp(word, "col") == 0; continue; }
        if (strcmp(word, "end") == 0) break;
        int r, g, b;
        if (sscanf(line, " %d , %d , %d", &r, &g, &b) == 3) pal.push_back({ (unsigned char)r, (unsigned char)g, (unsigned char)b });
    }
    fclose(f);
    Log("Car palette: %d colours", (int)pal.size());
    return pal;
}

void SpawnVehicle(const char* model, bool inside)
{
    uint32_t hash = Hash(model);
    if (!NATIVE(bool, IS_MODEL_IN_CDIMAGE, hash)) {
        Log("Spawn: %s (0x%08X) is not in this episode's files", model, hash);
        Features::NotifyPush(T("That vehicle isn't available in this episode"));
        return;
    }
    NATIVE(void, REQUEST_MODEL, hash);
    g_spawn.active = true;
    g_spawn.model = hash;
    g_spawn.inside = inside;
    g_spawn.since = GetTickCount();
    snprintf(g_spawn.name, sizeof(g_spawn.name), "%s", model);
}

// ---------------------------------------------------------------------------------------------
// Outfit
// ---------------------------------------------------------------------------------------------
const char* const kComponentNames[] = { "Head", "Top", "Legs", "Accessories", "Hands", "Shoes", "Jacket", "Hair", "Extra", "Teeth", "Face" };

void SetComponent(int comp, int drawable, int texture)
{
    if (!g_ped || comp < 0 || comp >= kComponentCount) return;
    NATIVE(void, SET_CHAR_COMPONENT_VARIATION, g_ped, comp, drawable, texture);
    g_outfitDirty = true;
}

// Number of props per model and anchor, learnt when the game refuses an index.
struct PropLimit { uint32_t model; int anchor; int count; };
std::vector<PropLimit> g_propLimits;

int PropIndex(int anchor)
{
    int idx = -1;
    NATIVE(void, GET_CHAR_PROP_INDEX, g_ped, anchor, &idx);
    return idx < 0 || idx > 64 ? -1 : idx;
}

int KnownPropCount(uint32_t model, int anchor)
{
    for (const PropLimit& l : g_propLimits) if (l.model == model && l.anchor == anchor) return l.count;
    return -1;
}

void SetPedProp(int anchor, int index)
{
    if (!g_ped || anchor < 0 || anchor > 1) return;
    unsigned model = 0;
    NATIVE(void, GET_CHAR_MODEL, g_ped, &model);
    int other = PropIndex(1 - anchor);
    if (index < 0) {
        NATIVE(void, CLEAR_ALL_CHAR_PROPS, g_ped);           // clears both: put the other one back
        if (other >= 0) NATIVE(void, SET_CHAR_PROP_INDEX, g_ped, 1 - anchor, other);
    } else {
        Log("Prop: model 0x%08X anchor %d -> %d", model, anchor, index);   // if this is the last line before a crash...
        NATIVE(void, SET_CHAR_PROP_INDEX, g_ped, anchor, index);
        if (PropIndex(anchor) != index) {
            if (KnownPropCount(model, anchor) < 0) g_propLimits.push_back({ model, anchor, index });
            Log("Prop: the game didn't take it - this model has %d on anchor %d", index, anchor);
            NATIVE(void, CLEAR_ALL_CHAR_PROPS, g_ped);
            if (other >= 0) NATIVE(void, SET_CHAR_PROP_INDEX, g_ped, 1 - anchor, other);
            if (index > 0) Features::NotifyPush(anchor == 0 ? T("No more hats for this character") : T("No more glasses for this character"));
            else Features::NotifyPush(anchor == 0 ? T("This character has no hats") : T("This character has no glasses"));
        }
    }
    g_outfitDirty = true;
}

// The main character's own clothes, taken when he's swapped for another model and put back when he
// returns (SET_PLAYERSETTINGS_MODEL_VARIATIONS_CHOICE gives a stock outfit, not what he wore).
// Kept per episode in RiffedMenuIV\player-outfit.ini so a restart or hot reload doesn't lose it.
struct SavedOutfit { bool valid = false; int d[kComponentCount], t[kComponentCount], prop[2]; };

std::string OutfitFile() { return Config::Dir() + "player-outfit.ini"; }

void WriteSavedOutfit(int episode, const SavedOutfit& o)
{
    char key[16]; snprintf(key, sizeof(key), "episode%d", episode);
    std::string line;
    for (int c = 0; c < kComponentCount; ++c) line += std::to_string(o.d[c]) + " " + std::to_string(o.t[c]) + " ";
    line += std::to_string(o.prop[0]) + " " + std::to_string(o.prop[1]);
    WritePrivateProfileStringA("outfit", key, line.c_str(), OutfitFile().c_str());
}

SavedOutfit ReadSavedOutfit(int episode)
{
    SavedOutfit o;
    char key[16]; snprintf(key, sizeof(key), "episode%d", episode);
    char buf[256] = "";
    GetPrivateProfileStringA("outfit", key, "", buf, sizeof(buf), OutfitFile().c_str());
    int n = 0, pos = 0, v[kComponentCount * 2 + 2];
    for (int read; n < kComponentCount * 2 + 2 && sscanf(buf + pos, "%d%n", &v[n], &read) == 1; pos += read) ++n;
    if (n != kComponentCount * 2 + 2) return o;
    for (int c = 0; c < kComponentCount; ++c) { o.d[c] = v[c * 2]; o.t[c] = v[c * 2 + 1]; }
    o.prop[0] = v[kComponentCount * 2]; o.prop[1] = v[kComponentCount * 2 + 1];
    o.valid = true;
    return o;
}

void RememberPlayerOutfit()
{
    SavedOutfit o;
    for (int c = 0; c < kComponentCount; ++c) {
        o.d[c] = NATIVE(int, GET_CHAR_DRAWABLE_VARIATION, g_ped, c);
        o.t[c] = NATIVE(int, GET_CHAR_TEXTURE_VARIATION, g_ped, c);
    }
    o.prop[0] = PropIndex(0); o.prop[1] = PropIndex(1);
    WriteSavedOutfit(NATIVE(int, GET_CURRENT_EPISODE), o);
    Log("Outfit: remembered the main character's clothes");
}

// false when nothing is remembered for this episode
bool RestorePlayerOutfit()
{
    SavedOutfit o = ReadSavedOutfit(NATIVE(int, GET_CURRENT_EPISODE));
    if (!o.valid) return false;
    for (int c = 0; c < kComponentCount; ++c) NATIVE(void, SET_CHAR_COMPONENT_VARIATION, g_ped, c, o.d[c], o.t[c]);
    NATIVE(void, CLEAR_ALL_CHAR_PROPS, g_ped);
    for (int a = 0; a < 2; ++a) if (o.prop[a] >= 0) NATIVE(void, SET_CHAR_PROP_INDEX, g_ped, a, o.prop[a]);
    return true;
}

void RandomOutfit()  { if (g_ped) { NATIVE(void, SET_CHAR_RANDOM_COMPONENT_VARIATION, g_ped); g_outfitDirty = true; } }

void DefaultOutfit()
{
    if (!g_ped) return;
    unsigned model = 0;
    NATIVE(void, GET_CHAR_MODEL, g_ped, &model);
    if (model == Hash("player")) NATIVE(void, SET_PLAYERSETTINGS_MODEL_VARIATIONS_CHOICE, g_player);   // stock clothes
    else NATIVE(void, SET_CHAR_DEFAULT_COMPONENT_VARIATION, g_ped);
    g_outfitDirty = true;
}

const char* const kSkinCategories[] = { "Story characters", "Emergency services", "Gangs", "Men", "Women" };
const int kSkinCategoryCount = sizeof(kSkinCategories) / sizeof(kSkinCategories[0]);
enum { kStory, kServices, kGangs, kMen, kWomen };

// Model names from common\data\peds.ide (all episodes) and TLAD/TBoGT\common\data\peds.ide.
const SkinEntry kSkins[] = {
    { "IG_Niko", "Niko Bellic", kStory, 1 }, { "IG_Niko", "Niko Bellic", kStory, 2 },
    { "ig_Roman", "Roman Bellic", kStory, -1 }, { "ig_Brucie", "Brucie Kibbutz", kStory, -1 },
    { "ig_LilJacob", "Little Jacob", kStory, -1 }, { "ig_Packie_Mc", "Packie McReary", kStory, -1 },
    { "ig_Dwayne", "Dwayne Forge", kStory, -1 }, { "ig_Playboy_X", "Playboy X", kStory, -1 },
    { "ig_Michelle", "Michelle", kStory, -1 }, { "ig_KateMc", "Kate McReary", kStory, -1 },
    { "ig_Mallorie", "Mallorie", kStory, -1 }, { "ig_Vlad", "Vlad Glebov", kStory, -1 },
    { "ig_Dmitri", "Dimitri Rascalov", kStory, -1 }, { "ig_Faustin", "Mikhail Faustin", kStory, -1 },
    { "ig_Bernie_Crane", "Bernie Crane", kStory, -1 }, { "ig_Francis_Mc", "Francis McReary", kStory, -1 },
    { "ig_Derrick_Mc", "Derrick McReary", kStory, -1 }, { "IG_Ray_Boccino", "Ray Boccino", kStory, -1 },
    { "ig_Jimmy", "Jimmy Pegorino", kStory, -1 }, { "ig_Bulgarin", "Ray Bulgarin", kStory, -1 },
    { "ig_Manny", "Manny Escuela", kStory, -1 }, { "ig_Badman", "Badman", kStory, -1 },
    { "ig_Gracie", "Gracie Ancelotti", kStory, -1 }, { "ig_Mickey", "Mickey", kStory, -1 },
    { "ig_Phil_Bell", "Phil Bell", kStory, -1 }, { "ig_JohnnyBiker", "Johnny Klebitz", kStory, 0 },
    { "ig_Luis", "Luis Lopez", kStory, 0 },
    { "IG_Billy", "Billy Grey", kStory, 1 }, { "IG_Clay", "Clay Simons", kStory, 1 }, { "IG_Terry", "Terry Thorpe", kStory, 1 },
    { "IG_Jim_Fitz", "Jim Fitzgerald", kStory, 1 }, { "IG_BrianJ", "Brian Jeremy", kStory, 1 }, { "IG_Malc", "Malc", kStory, 1 },
    { "IG_AshleyA", "Ashley Butler", kStory, 1 }, { "IG_Evan", "Evan Moss", kStory, 1 },
    { "IG_Tony", "Gay Tony", kStory, 2 }, { "IG_Yusef", "Yusuf Amir", kStory, 2 }, { "IG_Armando", "Armando Torres", kStory, 2 },
    { "IG_Henrique", "Henrique Bardas", kStory, 2 }, { "IG_Mori_K", "Mori Kibbutz", kStory, 2 }, { "IG_Rocco", "Rocco Pelosi", kStory, 2 },
    { "IG_Brucie2", "Brucie Kibbutz", kStory, 2 }, { "IG_Johnny2", "Johnny Klebitz", kStory, 2 }, { "IG_Bulgarin2", "Ray Bulgarin", kStory, 2 },
    { "IG_Timur", "Timur", kStory, 2 },

    { "M_Y_Cop", "Police officer", kServices, -1 }, { "M_Y_Cop_Traffic", "Traffic cop", kServices, -1 },
    { "M_M_FatCop_01", "Police sergeant", kServices, -1 }, { "M_Y_STROOPER", "State trooper", kServices, -1 },
    { "M_Y_Swat", "NOOSE officer", kServices, -1 }, { "M_M_FBI", "FIB agent", kServices, -1 },
    { "M_Y_Fireman", "Firefighter", kServices, -1 }, { "M_Y_pmedic", "Paramedic", kServices, -1 },
    { "M_M_securityman", "Security guard", kServices, -1 }, { "M_M_ARMOURED", "Armoured van guard", kServices, -1 },
    { "M_Y_prison", "Prisoner", kServices, -1 }, { "M_Y_Prisonguard", "Prison guard", kServices, 1 },

    { "M_Y_GRus_Lo_01", "Russian mobster", kGangs, -1 }, { "M_Y_GMaf_Hi_01", "Italian mobster", kGangs, -1 },
    { "M_Y_GIRI_Lo_01", "Irish mobster", kGangs, -1 }, { "M_Y_GAlb_Lo_01", "Albanian gangster", kGangs, -1 },
    { "M_Y_GJam_Lo_01", "Jamaican gangster", kGangs, -1 }, { "M_Y_GAfr_Lo_01", "Street gangster", kGangs, -1 },
    { "M_Y_GLAT_Lo_01", "Spanish Lords member", kGangs, -1 }, { "M_Y_GKor_Lo_01", "Korean mobster", kGangs, -1 },
    { "M_Y_GTri_Lo_01", "Triad member", kGangs, -1 }, { "M_Y_GBik_Lo_01", "Biker", kGangs, -1 },
    { "M_Y_GLost_01", "The Lost MC biker", kGangs, 1 }, { "M_Y_GAngels_01", "Angels of Death biker", kGangs, 1 },
    { "M_Y_E2Russian_01", "Russian bodyguard", kGangs, 2 },

    { "M_Y_business_01", "Businessman", kMen, -1 }, { "M_M_Lawyer_01", "Lawyer", kMen, -1 },
    { "M_Y_construct_01", "Construction worker", kMen, -1 }, { "M_M_Taxidriver", "Taxi driver", kMen, -1 },
    { "M_M_doctor_01", "Doctor", kMen, -1 }, { "M_M_pilot", "Pilot", kMen, -1 },
    { "M_M_Postal_01", "Postman", kMen, -1 }, { "M_Y_FF_Burger_R", "Burger Shot worker", kMen, -1 },
    { "M_Y_FF_Cluck_R", "Cluckin' Bell worker", kMen, -1 }, { "M_Y_bouncer_01", "Bouncer", kMen, -1 },
    { "M_Y_Gymguy_01", "Gym guy", kMen, -1 }, { "M_Y_runner", "Jogger", kMen, -1 },
    { "M_Y_Tourist_02", "Tourist", kMen, -1 }, { "M_O_Mobster", "Old mobster", kMen, -1 },
    { "M_M_Genbum_01", "Homeless man", kMen, -1 }, { "M_M_SaxPlayer_01", "Saxophone player", kMen, -1 },

    { "F_Y_Business_01", "Businesswoman", kWomen, -1 }, { "F_Y_Doctor_01", "Female doctor", kWomen, -1 },
    { "F_Y_nurse", "Nurse", kWomen, -1 }, { "F_Y_waitress_01", "Waitress", kWomen, -1 },
    { "F_Y_Gymgal_01", "Gym girl", kWomen, -1 }, { "F_Y_Socialite", "Socialite", kWomen, -1 },
    { "F_Y_shopper_05", "Shopper", kWomen, -1 }, { "f_Y_Tourist_01", "Female tourist", kWomen, -1 },
    { "F_Y_hooker_01", "Hooker", kWomen, -1 }, { "F_Y_STRIPPERC01", "Stripper", kWomen, -1 },
    { "F_Y_GLost_01", "The Lost MC woman", kWomen, 1 }, { "F_Y_HotChick_01", "Club girl", kWomen, 2 },
};
const int kSkinCount = sizeof(kSkins) / sizeof(kSkins[0]);

const SkinEntry* SkinByHash(uint32_t hash)
{
    for (int i = 0; i < kSkinCount; ++i) if (Hash(kSkins[i].model) == hash) return &kSkins[i];
    return nullptr;
}

void ChangeModel(const char* model)
{
    if (!model) model = "player";
    uint32_t hash = Hash(model);
    if (!NATIVE(bool, IS_MODEL_IN_CDIMAGE, hash)) {
        Log("Model: %s (0x%08X) is not in this episode's files", model, hash);
        Features::NotifyPush(T("That character isn't available in this episode"));
        return;
    }
    NATIVE(void, REQUEST_MODEL, hash);
    g_model.active = true;
    g_model.force = false;
    g_model.model = hash;
    g_model.since = GetTickCount();
    snprintf(g_model.name, sizeof(g_model.name), "%s", model);
}

namespace {
// Weapons with their ammo, to give back after something took them (model change, arrest).
struct HeldWeapons { int n = 0; int id[48]; unsigned ammo[48]; int current = 0; };

HeldWeapons CaptureWeapons()
{
    HeldWeapons h;
    int episode = NATIVE(int, GET_CURRENT_EPISODE);
    for (int i = 0; i < kWeaponCount && h.n < 48; ++i) {
        int w = kWeapons[i].id;
        if (kWeapons[i].episode >= 0 && kWeapons[i].episode != episode) continue;
        if (!NATIVE(bool, HAS_CHAR_GOT_WEAPON, g_ped, w)) continue;
        unsigned ammo = 0;
        NATIVE(void, GET_AMMO_IN_CHAR_WEAPON, g_ped, w, &ammo);
        h.id[h.n] = w; h.ammo[h.n] = ammo; ++h.n;
    }
    NATIVE(void, GET_CURRENT_CHAR_WEAPON, g_ped, &h.current);
    return h;
}

void RestoreWeapons(const HeldWeapons& h)
{
    for (int i = 0; i < h.n; ++i) NATIVE(void, GIVE_WEAPON_TO_CHAR, g_ped, h.id[i], std::max(h.ammo[i], 1u), false);
    if (h.current > 0) NATIVE(void, SET_CURRENT_CHAR_WEAPON, g_ped, h.current, true);
}

int CountWeapons()
{
    int episode = NATIVE(int, GET_CURRENT_EPISODE), n = 0;
    for (int i = 0; i < kWeaponCount; ++i)
        if ((kWeapons[i].episode < 0 || kWeapons[i].episode == episode) && NATIVE(bool, HAS_CHAR_GOT_WEAPON, g_ped, kWeapons[i].id)) ++n;
    return n;
}

// Keep weapons when busted. The game takes them when the player respawns at the police station
// (on death it doesn't). Snapshot twice a second while playing; when an arrest starts
// (IS_PLAYER_BEING_ARRESTED, or GET_TIME_SINCE_LAST_ARREST just reset - what main.sco checks)
// the snapshot freezes, and once the player is back in control with no weapons it's given back.
// Breaking free from the arrest with the weapons still there cancels it.
void TickKeepWeapons(bool playing)
{
    static HeldWeapons snap;
    static bool pending = false;
    static DWORD since = 0, lastSnap = 0, restoredAt = 0;
    if (!g_toggles.keepWeaponsBusted) { pending = false; return; }
    bool arresting = NATIVE(bool, IS_PLAYER_BEING_ARRESTED);
    int sinceArrest = NATIVE(int, GET_TIME_SINCE_LAST_ARREST);
    bool justArrested = sinceArrest != -1 && sinceArrest < 3000;
    DWORD now = GetTickCount();

    bool settled = restoredAt == 0 || now - restoredAt > 10000;   // the arrest timer is still fresh right after
    if (!pending && settled && (arresting || justArrested) && snap.n > 0) {
        pending = true;
        since = now;
        Log("Busted: keeping %d weapons", snap.n);
    }
    if (pending) {
        if (!playing || arresting || NATIVE(bool, IS_CHAR_DEAD, g_ped)) return;
        int have = CountWeapons();
        if (have == 0) {
            RestoreWeapons(snap);
            pending = false;
            restoredAt = now;
            Log("Busted: %d weapons given back", snap.n);
        } else if (now - since > 3000 && (sinceArrest == -1 || sinceArrest > 15000)) {
            pending = false;          // broke free: nothing was taken
            Log("Busted: no arrest after all");
        } else if (now - since > 120000) {
            pending = false;
            Log("Busted: gave up waiting (weapons never went)");
        }
        return;
    }
    if (playing && !arresting && now - lastSnap > 500) {
        lastSnap = now;
        snap = CaptureWeapons();
    }
}

// Missions and cutscenes expect the main character's model: another one crashes the game when a
// cutscene starts (seen with a random-character encounter as NOOSE). Swap back before that.
void TickSafeModel()
{
    if (!g_toggles.safeModel || g_model.active) return;
    static DWORD last = 0;
    if (GetTickCount() - last < 100) return;
    last = GetTickCount();
    // HAS_CUTSCENE_LOADED is true in free roam, so only the mission flag counts. The cutscene natives
    // are logged when they change, to see what an encounter looks like.
    bool mission = NATIVE(bool, GET_MISSION_FLAG);
    int cs = NATIVE(bool, HAS_CUTSCENE_LOADED) | NATIVE(bool, HAS_CUTSCENE_FINISHED) << 1;
    static int lastMission = -1, lastCs = -1;
    if (mission != lastMission || cs != lastCs) {
        Log("State: mission flag %d, cutscene loaded %d finished %d", mission, cs & 1, cs >> 1);
        lastMission = mission; lastCs = cs;
    }
    unsigned model = 0;
    NATIVE(void, GET_CHAR_MODEL, g_ped, &model);
    if (model == Hash("player") || !mission) return;
    Log("Model: a mission started - back to the main character");
    ChangeModel(nullptr);
    g_model.force = true;
    Features::NotifyPush(T("Back to the main character for the mission"));
}

void TickModel()
{
    if (!g_model.active) return;
    if (!NATIVE(bool, HAS_MODEL_LOADED, g_model.model)) {
        if (GetTickCount() - g_model.since > 8000) {
            Log("Model: %s did not load in time", g_model.name);
            NATIVE(void, MARK_MODEL_AS_NO_LONGER_NEEDED, g_model.model);
            Features::NotifyPush(T("The character took too long to load - try again"));
            g_model.active = false;
        } else {
            NATIVE(void, REQUEST_MODEL, g_model.model);
        }
        return;
    }
    if (g_veh && !g_model.force) return;   // swapping inside a vehicle is risky: wait until on foot (unless a mission needs it)
    g_model.active = false;
    g_model.force = false;

    // The new ped starts with nothing: remember weapons (with ammo), health and armour.
    HeldWeapons held = CaptureWeapons();
    unsigned hp = 0, ar = 0;
    NATIVE(void, GET_CHAR_HEALTH, g_ped, &hp);
    NATIVE(void, GET_CHAR_ARMOUR, g_ped, &ar);

    unsigned oldModel = 0;
    NATIVE(void, GET_CHAR_MODEL, g_ped, &oldModel);
    if (oldModel == Hash("player") && g_model.model != oldModel) RememberPlayerOutfit();
    NATIVE(void, CHANGE_PLAYER_MODEL, g_player, g_model.model);
    NATIVE(void, MARK_MODEL_AS_NO_LONGER_NEEDED, g_model.model);
    int ped = 0;
    NATIVE(void, GET_PLAYER_CHAR, g_player, &ped);
    if (!ped || !NATIVE(bool, DOES_CHAR_EXIST, ped)) { Log("Model: no player ped after the change"); g_ped = 0; return; }
    g_ped = ped;
    if (g_model.model == Hash("player")) {
        if (!RestorePlayerOutfit()) NATIVE(void, SET_PLAYERSETTINGS_MODEL_VARIATIONS_CHOICE, g_player);
    }
    else NATIVE(void, SET_CHAR_DEFAULT_COMPONENT_VARIATION, g_ped);
    RestoreWeapons(held);
    if (hp > 0) NATIVE(void, SET_CHAR_HEALTH, g_ped, hp);
    if (ar > 0) NATIVE(void, ADD_ARMOUR_TO_CHAR, g_ped, ar);
    g_godPed = true;              // god mode state belongs to the old ped: re-apply or clear on this one
    g_outfitDirty = true;
    Log("Model: player is now %s (ped %d, %d weapons back)", g_model.name, g_ped, held.n);
}

void ReadOutfit(LiveState::Component* comps, int* props, int* propCount)
{
    for (int c = 0; c < kComponentCount; ++c) {
        int d = NATIVE(int, GET_CHAR_DRAWABLE_VARIATION, g_ped, c);
        int dn = NATIVE(int, GET_NUMBER_OF_CHAR_DRAWABLE_VARIATIONS, g_ped, c);
        int t = NATIVE(int, GET_CHAR_TEXTURE_VARIATION, g_ped, c);
        int tn = NATIVE(int, GET_NUMBER_OF_CHAR_TEXTURE_VARIATIONS, g_ped, c, d);
        comps[c] = { (signed char)std::clamp(d, 0, 127), (signed char)std::clamp(dn, 0, 127),
                     (signed char)std::clamp(t, 0, 127), (signed char)std::clamp(tn, 0, 127) };
    }
    unsigned model = 0;
    NATIVE(void, GET_CHAR_MODEL, g_ped, &model);
    for (int a = 0; a < 2; ++a) { props[a] = PropIndex(a); propCount[a] = KnownPropCount(model, a); }
}
}

namespace {
// ---------------------------------------------------------------------------
// Bodyguards
// ---------------------------------------------------------------------------
struct Guard { int ped; int blip; };
Guard    g_guards[kMaxBodyguards];
int      g_guardCount = 0;
int      g_guardPending = 0;        // waiting for the model
uint32_t g_guardModel = 0;
std::vector<int> g_guardWeapons;
DWORD    g_guardSince = 0;
int      g_guardGodOn = -1;         // invincibility last applied (-1: apply again)
bool     g_guardsHateCops = false;  // set while the player is wanted

int PlayerGroup() { int g = 0; NATIVE(void, GET_PLAYER_GROUP, g_player, &g); return g; }

void ReleaseGuard(Guard& g, bool keepAlive)
{
    if (g.blip && NATIVE(bool, DOES_BLIP_EXIST, g.blip)) NATIVE(void, REMOVE_BLIP, g.blip);
    g.blip = 0;
    if (g.ped && NATIVE(bool, DOES_CHAR_EXIST, g.ped)) {
        if (keepAlive) {
            NATIVE(void, SET_CHAR_NEVER_LEAVES_GROUP, g.ped, false);
            NATIVE(void, REMOVE_CHAR_FROM_GROUP, g.ped);
            NATIVE(void, SET_CHAR_INVINCIBLE, g.ped, false);
            NATIVE(void, SET_CHAR_PROOFS, g.ped, false, false, false, false, false);
        }
        NATIVE(void, MARK_CHAR_AS_NO_LONGER_NEEDED, &g.ped);
    }
    g.ped = 0;
}

void SpawnGuard()
{
    int i = g_guardCount;
    float side = (i % 2 ? 1.5f : -1.5f) * (1 + i / 2);
    float x, y, z;
    NATIVE(void, GET_OFFSET_FROM_CHAR_IN_WORLD_COORDS, g_ped, side, -2.0f, 0.0f, &x, &y, &z);
    int ped = 0;
    NATIVE(void, CREATE_CHAR, 26, g_guardModel, x, y, z, &ped, true);
    if (!ped || !NATIVE(bool, DOES_CHAR_EXIST, ped)) { Log("Bodyguard: CREATE_CHAR failed"); return; }
    const SkinEntry* skin = SkinByHash(g_guardModel);
    if (skin && skin->cat == 0) NATIVE(void, SET_CHAR_DEFAULT_COMPONENT_VARIATION, ped);   // story characters: their own look
    else NATIVE(void, SET_CHAR_RANDOM_COMPONENT_VARIATION, ped);
    float heading = 0;
    NATIVE(void, GET_CHAR_HEADING, g_ped, &heading);
    NATIVE(void, SET_CHAR_HEADING, ped, heading);
    for (int w : g_guardWeapons) NATIVE(void, GIVE_WEAPON_TO_CHAR, ped, w, 30000, false);
    if (!g_guardWeapons.empty()) NATIVE(void, SET_CURRENT_CHAR_WEAPON, ped, g_guardWeapons[0], true);
    // As dwayne_backup.sco sets up his crew.
    static int combatDm = 0;
    if (!combatDm) NATIVE(void, LOAD_COMBAT_DECISION_MAKER, 9, &combatDm);
    if (combatDm) NATIVE(void, SET_COMBAT_DECISION_MAKER, ped, combatDm);
    NATIVE(void, SET_LOAD_COLLISION_FOR_CHAR_FLAG, ped, true);
    NATIVE(void, SET_BLOCKING_OF_NON_TEMPORARY_EVENTS, ped, false);   // in the group they must react (being shot, enemies)
    NATIVE(void, SET_CHAR_RELATIONSHIP_GROUP, ped, 0);
    NATIVE(void, SET_CHAR_RELATIONSHIP, ped, 0, 0);
    if (g_guardsHateCops) NATIVE(void, SET_CHAR_RELATIONSHIP, ped, 5, 3);
    NATIVE(void, SET_CHAR_WILL_USE_COVER, ped, true);
    NATIVE(void, SET_CHAR_WILL_DO_DRIVEBYS, ped, true);
    NATIVE(void, SET_CHAR_SUFFERS_CRITICAL_HITS, ped, false);
    NATIVE(void, SET_CHAR_MAX_HEALTH, ped, 600);
    NATIVE(void, SET_CHAR_HEALTH, ped, 600);
    NATIVE(void, ADD_ARMOUR_TO_CHAR, ped, 100);
    NATIVE(void, SET_CHAR_ACCURACY, ped, 75);
    NATIVE(void, SET_CHAR_WILL_MOVE_WHEN_INJURED, ped, false);
    NATIVE(void, SET_CHAR_CANT_BE_DRAGGED_OUT, ped, true);
    int group = PlayerGroup();
    NATIVE(void, SET_GROUP_MEMBER, group, ped);
    NATIVE(void, SET_CHAR_NEVER_LEAVES_GROUP, ped, true);
    NATIVE(void, SET_GROUP_SEPARATION_RANGE, group, 9999.0f);
    int blip = 0;
    NATIVE(void, ADD_BLIP_FOR_CHAR, ped, &blip);
    if (blip) { NATIVE(void, SET_BLIP_AS_FRIENDLY, blip, true); NATIVE(void, CHANGE_BLIP_SCALE, blip, 0.6f); }
    g_guards[g_guardCount++] = { ped, blip };
    g_guardGodOn = -1;
    Log("Bodyguard: ped %d spawned (model 0x%08X, %d weapons), %d now", ped, g_guardModel, (int)g_guardWeapons.size(), g_guardCount);
}

// Far behind (a teleport, a respawn): bring them back next to the player, or into a free seat.
void CatchUp(Guard& g, int index)
{
    float gx, gy, gz, px, py, pz, d = 0;
    NATIVE(void, GET_CHAR_COORDINATES, g.ped, &gx, &gy, &gz);
    NATIVE(void, GET_CHAR_COORDINATES, g_ped, &px, &py, &pz);
    NATIVE(void, GET_DISTANCE_BETWEEN_COORDS_3D, gx, gy, gz, px, py, pz, &d);
    if (d < 120.0f) return;
    if (g_veh) {
        if (NATIVE(bool, IS_CHAR_IN_ANY_CAR, g.ped)) return;    // driving their own way to us
        unsigned seats = 0;
        NATIVE(void, GET_MAXIMUM_NUMBER_OF_PASSENGERS, g_veh, &seats);
        for (unsigned s = 0; s < seats; ++s)
            if (NATIVE(bool, IS_CAR_PASSENGER_SEAT_FREE, g_veh, s)) { NATIVE(void, WARP_CHAR_INTO_CAR_AS_PASSENGER, g.ped, g_veh, s); return; }
        return;
    }
    float side = (index % 2 ? 1.5f : -1.5f) * (1 + index / 2), x, y, z;
    NATIVE(void, GET_OFFSET_FROM_CHAR_IN_WORLD_COORDS, g_ped, side, -2.0f, 0.0f, &x, &y, &z);
    NATIVE(void, SET_CHAR_COORDINATES, g.ped, x, y, z);
}

void TickBodyguards()
{
    // Drop the dead and the gone.
    for (int i = 0; i < g_guardCount;) {
        Guard& g = g_guards[i];
        if (!NATIVE(bool, DOES_CHAR_EXIST, g.ped) || NATIVE(bool, IS_CHAR_DEAD, g.ped)) {
            Log("Bodyguard: ped %d is gone", g.ped);
            ReleaseGuard(g, false);
            g_guards[i] = g_guards[--g_guardCount];
        } else ++i;
    }
    if (g_guardCount == 0 && g_guardPending == 0) return;

    // Missions set up their own people and may not expect ours.
    static DWORD lastMission = 0;
    if (GetTickCount() - lastMission > 500) {
        lastMission = GetTickCount();
        if (g_guardCount && NATIVE(bool, GET_MISSION_FLAG)) {
            DismissBodyguards();
            Features::NotifyPush(T("Bodyguards dismissed for the mission"));
            return;
        }
    }

    if (g_guardPending > 0) {
        if (NATIVE(bool, HAS_MODEL_LOADED, g_guardModel)) {
            if (g_guardCount < kMaxBodyguards) SpawnGuard();
            if (--g_guardPending == 0 || g_guardCount >= kMaxBodyguards) { g_guardPending = 0; NATIVE(void, MARK_MODEL_AS_NO_LONGER_NEEDED, g_guardModel); }
        } else if (GetTickCount() - g_guardSince > 8000) {
            Log("Bodyguard: model 0x%08X did not load in time", g_guardModel);
            Features::NotifyPush(T("The character took too long to load - try again"));
            g_guardPending = 0;
            NATIVE(void, MARK_MODEL_AS_NO_LONGER_NEEDED, g_guardModel);
        } else NATIVE(void, REQUEST_MODEL, g_guardModel);
    }

    int god = g_toggles.guardGod ? 1 : 0;
    if (god != g_guardGodOn) {
        g_guardGodOn = god;
        for (int i = 0; i < g_guardCount; ++i) {
            NATIVE(void, SET_CHAR_INVINCIBLE, g_guards[i].ped, god != 0);
            NATIVE(void, SET_CHAR_PROOFS, g_guards[i].ped, god != 0, god != 0, god != 0, god != 0, god != 0);
        }
    }

    // While wanted they fight the police, as the episodes' backup crews do (ability_backup.sco):
    // relationship 5 (hate) with group 3 (cops); cleared again when the stars are gone.
    bool wanted = NATIVE(bool, IS_WANTED_LEVEL_GREATER, g_player, 0);
    if (wanted != g_guardsHateCops) {
        g_guardsHateCops = wanted;
        for (int i = 0; i < g_guardCount; ++i) {
            if (wanted) NATIVE(void, SET_CHAR_RELATIONSHIP, g_guards[i].ped, 5, 3);
            else { NATIVE(void, CLEAR_CHAR_RELATIONSHIP, g_guards[i].ped, 5, 3); NATIVE(void, CLEAR_CHAR_TASKS, g_guards[i].ped); }
        }
        Log("Bodyguard: %s the police", wanted ? "fighting" : "no longer fighting");
    }

    static DWORD lastCatchUp = 0;
    if (GetTickCount() - lastCatchUp > 1000) {
        lastCatchUp = GetTickCount();
        for (int i = 0; i < g_guardCount; ++i) CatchUp(g_guards[i], i);
    }
}
}

bool IsBodyguard(int ped)
{
    for (int i = 0; i < g_guardCount; ++i) if (g_guards[i].ped == ped) return true;
    return false;
}

void AddBodyguard(uint32_t model, const std::vector<int>& weapons)
{
    if (!g_ped) return;
    if (g_guardCount + g_guardPending >= kMaxBodyguards) { Features::NotifyPush(T("You can't have more than 7 bodyguards")); return; }
    if (!NATIVE(bool, IS_MODEL_IN_CDIMAGE, model)) {
        Features::NotifyPush(T("That character isn't available in this episode"));
        return;
    }
    if (g_guardPending && model != g_guardModel) { NATIVE(void, MARK_MODEL_AS_NO_LONGER_NEEDED, g_guardModel); g_guardPending = 0; }
    g_guardModel = model;
    g_guardWeapons = weapons;
    NATIVE(void, REQUEST_MODEL, model);
    ++g_guardPending;
    g_guardSince = GetTickCount();
}

void DismissBodyguards()
{
    for (int i = 0; i < g_guardCount; ++i) ReleaseGuard(g_guards[i], true);
    if (g_guardCount) Log("Bodyguard: %d dismissed", g_guardCount);
    g_guardCount = 0;
    if (g_guardPending) { g_guardPending = 0; NATIVE(void, MARK_MODEL_AS_NO_LONGER_NEEDED, g_guardModel); }
    if (g_player >= 0) NATIVE(void, SET_GROUP_SEPARATION_RANGE, PlayerGroup(), 75.0f);   // the story's normal value
}

int BodyguardCount() { return g_guardCount + g_guardPending; }

void Tick()
{
    static unsigned ticks = 0;
    ++ticks;
    LiveState live;
    live.scriptHook = true;
    live.ticks = ticks;

    g_player = NATIVE(int, CONVERT_INT_TO_PLAYERINDEX, NATIVE(int, GET_PLAYER_ID));
    int ped = 0;
    NATIVE(void, GET_PLAYER_CHAR, g_player, &ped);
    g_ped = (ped && NATIVE(bool, DOES_CHAR_EXIST, ped)) ? ped : 0;
    RefreshVehicle();
    if (ticks == 1) Log("Game tick: player index %d, ped %d, vehicle %d", g_player, g_ped, g_veh);

    if (g_ped) {
        Features::RunQueued();
        bool playing = NATIVE(bool, IS_PLAYER_PLAYING, g_player);
        TickKeepWeapons(playing);
        if (playing) {
            TickPlayer();
            TickPlayerExtras();
            TickVehicle();
            TickAutoFlip();
            TickKeepClean();
            TickLights();
            TickNoclip();
            TickGameSpeed();
            TickSpawn();
            TickSafeModel();
            TickModel();
            TickTeleport();
            TickBodyguards();
            TickDrunk();
            TickMission();
            TickMissionPass();
            TickReplay();
            Combat::Tick();
            Esp::Tick();
        }
        TickWeaponTuning();
        TickWorld(live);

        unsigned hp = 0, ar = 0, w = 0;
        NATIVE(void, GET_CHAR_HEALTH, g_ped, &hp);
        NATIVE(void, GET_CHAR_ARMOUR, g_ped, &ar);
        NATIVE(void, STORE_WANTED_LEVEL, g_player, &w);
        live.inGame = true;
        live.health = (int)hp;
        live.armour = (int)ar;
        live.wanted = (int)w;
        NATIVE(void, GET_CHAR_COORDINATES, g_ped, &live.x, &live.y, &live.z);
        NATIVE(void, GET_CHAR_HEADING, g_ped, &live.heading);
        int money = 0;
        NATIVE(void, STORE_SCORE, g_player, &money);
        live.money = money;
        // Episode and owned weapons: refreshed twice a second, the rest of the time the last values stay.
        static int episode = 0;
        static unsigned long long owned = 0;
        static DWORD lastWeapons = 0;
        static unsigned pedModel = 0;
        static int islands = -1;
        static LiveState::Component comps[kComponentCount] = {};
        static int props[2] = { -1, -1 }, propCount[2] = { -1, -1 };
        if (g_outfitDirty) { g_outfitDirty = false; NATIVE(void, GET_CHAR_MODEL, g_ped, &pedModel); ReadOutfit(comps, props, propCount); }
        if (GetTickCount() - lastWeapons > 500) {
            lastWeapons = GetTickCount();
            NATIVE(void, GET_CHAR_MODEL, g_ped, &pedModel);
            ReadOutfit(comps, props, propCount);
            islands = episode == 0 ? NATIVE(int, GET_INT_STAT, 363) : -1;
            episode = NATIVE(int, GET_CURRENT_EPISODE);
            owned = 0;
            for (int i = 0; i < kWeaponCount; ++i)
                if ((kWeapons[i].episode < 0 || kWeapons[i].episode == episode) && NATIVE(bool, HAS_CHAR_GOT_WEAPON, g_ped, kWeapons[i].id))
                    owned |= 1ull << kWeapons[i].id;
        }
        live.episode = episode;
        live.weapons = owned;
        live.pedModel = pedModel;
        live.islands = islands;
        live.guards = BodyguardCount();
        memcpy(live.comps, comps, sizeof(comps));
        for (int a = 0; a < 2; ++a) { live.prop[a] = props[a]; live.propCount[a] = propCount[a]; }
        RefreshVehicle();
        if (g_veh) {
            live.inVehicle = true;
            unsigned body = 0;
            NATIVE(void, GET_CAR_HEALTH, g_veh, &body);
            live.vehHealth = (int)body;
            live.engHealth = NATIVE(float, GET_ENGINE_HEALTH, g_veh);
            unsigned lock = 0;
            NATIVE(void, GET_CAR_DOOR_LOCK_STATUS, g_veh, &lock);
            live.doorLock = (int)lock;
            unsigned model = 0;
            NATIVE(void, GET_CAR_MODEL, g_veh, &model);
            live.vehModel = model;
            int c1 = -1, c2 = -1, c3 = -1, c4 = -1;
            NATIVE(void, GET_CAR_COLOURS, g_veh, &c1, &c2);
            NATIVE(void, GET_EXTRA_CAR_COLOURS, g_veh, &c3, &c4);
            live.colour1 = c1; live.colour2 = c2; live.colour3 = c3; live.colour4 = c4;
        }
    }
    Features::SetLive(live);
}

}
