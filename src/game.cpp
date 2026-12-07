#include "game.h"
#include "features.h"
#include "i18n.h"
#include "log.h"
#include "scripthook.h"
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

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

namespace {

int g_player = -1;   // player index for natives that take a Player
int g_ped = 0;       // player ped handle, 0 when there is none
int g_veh = 0;       // vehicle the player is using, 0 when on foot

// Vehicle we made indestructible, so we can undo it when the toggle goes off or we leave it.
int  g_godVeh = 0;
bool g_godPed = true;    // true at start: if god mode is off, clear it once (a previous core may have set it)

// Teleport to the map waypoint. The game only loads the ground near the player, so: move there
// frozen high above the point, ask for the collision, then look for the ground each frame and
// put the player (or the vehicle they drive) on it. Gives up after 4 s and drops at sea level.
struct PendingTeleport { bool active = false; float x = 0, y = 0; int entity = 0; bool car = false; DWORD since = 0; int frames = 0; };
PendingTeleport g_tp;

struct PendingSpawn { bool active = false; uint32_t model = 0; bool inside = false; DWORD since = 0; char name[48] = ""; };
PendingSpawn g_spawn;

bool VehicleExists(int v) { return v && NATIVE(bool, DOES_VEHICLE_EXIST, v); }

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
    NATIVE(void, MARK_CAR_AS_NO_LONGER_NEEDED, &car);   // the game may clean it up once you leave it
    Log("Spawn: %s -> vehicle %d at %.1f %.1f %.1f", g_spawn.name, car, sx, sy, z);
}

} // namespace

void FullHealth() { if (g_ped) NATIVE(void, SET_CHAR_HEALTH, g_ped, 200u); }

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

void TickTeleport()
{
    if (!g_tp.active) return;
    bool exists = g_tp.car ? VehicleExists(g_tp.entity) : NATIVE(bool, DOES_CHAR_EXIST, g_tp.entity);
    if (!exists) { g_tp.active = false; return; }
    ++g_tp.frames;
    NATIVE(void, REQUEST_COLLISION_AT_POSN, g_tp.x, g_tp.y, 200.0f);
    if (g_tp.frames == 2) NATIVE(void, LOAD_ALL_OBJECTS_NOW);   // stream the area in right away (one short hitch)
    float ground = 0;
    for (float from : { 1000.0f, 400.0f, 150.0f }) {
        float z = 0;
        NATIVE(void, GET_GROUND_Z_FOR_3D_COORD, g_tp.x, g_tp.y, from, &z);
        if (z != 0.0f) { ground = z; break; }
    }
    bool timedOut = GetTickCount() - g_tp.since > 4000;
    if (ground == 0.0f && !timedOut) return;
    float z = ground != 0.0f ? ground + 1.0f : 1.0f;
    PlaceEntity(g_tp.entity, g_tp.car, g_tp.x, g_tp.y, z);
    Freeze(g_tp.entity, g_tp.car, false);
    g_tp.active = false;
    Log("Teleport: waypoint %.1f %.1f -> z %.1f after %d frames%s", g_tp.x, g_tp.y, z, g_tp.frames, timedOut ? " (no ground found)" : "");
    Features::NotifyPush(T("Teleported to the waypoint"));
}

// Time and weather holds. Turning a hold on keeps what the game shows at that moment; on the
// first tick (game start, hot reload) the saved time/weather is used instead.
void TickWorld(LiveState& live)
{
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

// The waypoint is the blip with icon 8. DOES_BLIP_EXIST may only know script blips, so a blip
// counts when it has coordinates. If the direct lookup fails, walk every icon's blips and take
// one whose sprite is 8; either way the log says what the game returned.
bool BlipCoords(int blip, float* v)
{
    v[0] = v[1] = v[2] = 0;
    if (!blip) return false;
    NATIVE(void, GET_BLIP_COORDS, blip, v);
    return v[0] != 0.0f || v[1] != 0.0f;
}

bool FindWaypoint(float* v)
{
    int blip = NATIVE(int, GET_FIRST_BLIP_INFO_ID, 8);
    bool exists = blip && NATIVE(bool, DOES_BLIP_EXIST, blip);
    bool ok = BlipCoords(blip, v);
    Log("Teleport: GET_FIRST_BLIP_INFO_ID(8) -> %d, exists %d, coords %.1f %.1f %.1f", blip, exists, v[0], v[1], v[2]);
    if (ok) return true;

    int found = 0;
    for (int icon = 0; icon < 100 && !found; ++icon) {
        int b = NATIVE(int, GET_FIRST_BLIP_INFO_ID, icon);
        for (int n = 0; b && n < 64; ++n, b = NATIVE(int, GET_NEXT_BLIP_INFO_ID, icon)) {
            float c[4];
            BlipCoords(b, c);
            int sprite = NATIVE(int, GET_BLIP_SPRITE, b);
            int type = NATIVE(int, GET_BLIP_INFO_ID_TYPE, b);
            int display = NATIVE(int, GET_BLIP_INFO_ID_DISPLAY, b);
            Log("  blip %d: icon list %d, sprite %d, type %d, display %d, at %.1f %.1f %.1f", b, icon, sprite, type, display, c[0], c[1], c[2]);
            if (sprite == 8 && (c[0] != 0.0f || c[1] != 0.0f)) { found = b; memcpy(v, c, sizeof(c)); break; }
        }
    }
    Log("Teleport: blip scan %s", found ? "found the waypoint" : "found no waypoint");
    return found != 0;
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
    g_tp = PendingTeleport{};
    g_tp.active = true;
    g_tp.x = v[0]; g_tp.y = v[1];
    g_tp.car = g_veh != 0;
    g_tp.entity = g_tp.car ? g_veh : g_ped;
    g_tp.since = GetTickCount();
    Freeze(g_tp.entity, g_tp.car, true);
    PlaceEntity(g_tp.entity, g_tp.car, g_tp.x, g_tp.y, 200.0f);   // high up while the ground loads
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
    g_veh = 0;
    if (g_ped && NATIVE(bool, IS_CHAR_IN_ANY_CAR, g_ped)) {
        int v = 0;
        NATIVE(void, GET_CAR_CHAR_IS_USING, g_ped, &v);
        if (VehicleExists(v)) g_veh = v;
    }
    if (ticks == 1) Log("Game tick: player index %d, ped %d, vehicle %d", g_player, g_ped, g_veh);

    if (g_ped) {
        Features::RunQueued();
        if (NATIVE(bool, IS_PLAYER_PLAYING, g_player)) {
            TickPlayer();
            TickVehicle();
            TickSpawn();
            TickTeleport();
        }
        TickWorld(live);

        unsigned hp = 0, ar = 0, w = 0;
        NATIVE(void, GET_CHAR_HEALTH, g_ped, &hp);
        NATIVE(void, GET_CHAR_ARMOUR, g_ped, &ar);
        NATIVE(void, STORE_WANTED_LEVEL, g_player, &w);
        live.inGame = true;
        live.health = (int)hp;
        live.armour = (int)ar;
        live.wanted = (int)w;
        if (g_veh) {
            live.inVehicle = true;
            unsigned body = 0;
            NATIVE(void, GET_CAR_HEALTH, g_veh, &body);
            live.vehHealth = (int)body;
            live.engHealth = NATIVE(float, GET_ENGINE_HEALTH, g_veh);
            unsigned model = 0;
            NATIVE(void, GET_CAR_MODEL, g_veh, &model);
            live.vehModel = model;
        }
    }
    Features::SetLive(live);
}

}
