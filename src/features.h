#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Trainer state shared between the menu (render thread) and the game tick (ScriptHook's
// script thread). Every field in Toggles is saved by config.cpp.
//
// The two threads only share plain bools/ints here (a torn read just means a one-frame
// delay), plus the queue and live snapshot in Features, which are locked.

struct Toggles {
    // Player
    bool godMode        = false;
    bool neverWanted    = false;
    bool infiniteAmmo   = false;
    int  wantedLevel    = 0;        // last value picked on the slider
    bool infiniteArmour = false;
    bool neverTired     = false;    // unlimited sprint
    bool freezeWanted   = false;
    int  frozenWanted   = 0;        // the level held while frozen
    bool regenHealth    = false;
    bool regenArmour    = false;
    int  regenRate      = 5;        // points per second
    bool seatbelt       = false;    // never fly through the windscreen
    bool stayOnBike     = false;    // can't be knocked off a bike
    bool ignoredByAll   = false;    // police and people ignore the player
    bool invisible      = false;    // the player's ped isn't drawn
    bool noDrown        = false;    // can't drown in water or in a sinking vehicle
    bool hideHud        = false;    // not saved: always starts off
    bool hideRadar      = false;    // not saved: always starts off
    float trafficDensity = 1.0f;    // 0..1, 1 = the game's own amount
    float pedDensity     = 1.0f;
    float parkedDensity  = 1.0f;
    bool  noclip        = false;    // not saved: always starts off
    int   guardModel    = 0;        // bodyguard ped model hash (as int); 0 = NOOSE officer
    std::vector<int> guardWeapons = { 15 };   // bodyguard weapon ids, one per type (default carbine rifle)
    bool  guardGod      = false;    // bodyguards can't be hurt
    float noclipSpeed   = 15.0f;    // m/s, Shift x4
    bool  drunk         = false;    // not saved: the game always starts sober
    bool  drunkWalk     = true;     // also stumble on foot (player-steered ragdoll), not just the camera
    float drunkLevel    = 0.45f;    // drunk camera strength (the dates use 0.2-0.7)

    // Missions
    bool  replayKeepStory = true;   // mission replay puts the story variables back afterwards
    bool  friendliesGod = false;    // partners (blue/green blips, your group) can't be hurt

    // Weapon tuning (the game's weapon table: applies to everyone's guns)
    bool  rapidFire     = false;
    bool  perfectAim    = false;    // no spread
    bool  explodingBullets = false; // the player's bullets explode where they hit
    float damageMult    = 1.0f;     // 1-10

    // Aimbot
    bool  aimbot        = false;
    float aimFov        = 15.0f;    // degrees around the crosshair
    float aimDist       = 120.0f;   // metres
    int   aimBone       = 0;        // 0 head, 1 chest
    bool  aimEnemies    = true;     // mission enemies (red blips) and anyone who hurt you
    bool  aimCops       = true;
    bool  aimOthers     = false;    // everyone else
    bool  aimVisible    = true;     // only targets you can see
    bool  aimCircle     = true;     // draw the aim area around the crosshair while aiming
    bool  esp           = false;    // boxes over characters, through walls
    bool  espEnemies    = true;
    bool  espCops       = true;
    bool  espOthers     = false;
    bool  espFriends    = false;    // partners, bodyguards, your group
    bool  espBox        = true;     // corner box
    bool  espHealth     = true;
    bool  espDistance   = true;
    bool  espLines      = false;    // lines from the bottom of the screen
    float espRange      = 150.0f;   // metres

    // Vehicle
    bool vehicleGod     = false;
    bool autoRepair     = false;
    bool spawnInside    = true;
    bool keepClean      = false;
    bool boostKeyOn     = false;   // the boost key (Settings > Keys) only works when this is on
    int   headlights    = 0;       // 0 the game decides, 1 always off, 2 always on (FORCE_CAR_LIGHTS)
    float lightBoost    = 1.0f;    // headlight brightness, 1 = normal (SET_CAR_LIGHT_MULTIPLIER)
    bool updateNotify   = true;     // tell me when a new version is out
    bool updatePeriodic = true;     // check again every 30 minutes while playing   // the vehicle you're in never gets dirty
    bool keepWeaponsBusted = true; // give the weapons back after an arrest
    bool safeModel      = true;    // back to the main character when a mission or cutscene starts
    bool autoFlip       = false;
    std::vector<std::string> favorites;   // model names, in the user's order
    std::vector<std::string> favSkins;    // favourite characters (ped model names), in the user's order

    // World
    bool freezeTime     = false;
    int  frozenHour     = 12;       // the time the clock is held at
    int  frozenMinute   = 0;
    bool lockWeather    = false;
    int  lockedWeather  = 1;        // Game weather id, see Game::kWeathers
    float gameSpeed     = 1.0f;     // SET_TIME_SCALE, 0.1-1; not saved (starts normal, like noclip)
    bool  aimSlowmo     = false;    // slow motion while holding the right mouse button on foot
    float aimSpeed      = 0.3f;     // game speed while aiming (saved)

    // Interface
    int   menuKey    = 0x73;   // VK_F4
    int   noclipKey  = 0x74;   // VK_F5
    int   boostKey   = 0x47;   // G (the horn): tap = one boost, hold = continuous boost
    int   ragdollKey = 0;      // fall over; 0 = no key
    float textScale  = 1.0f;
    float opacity    = 1.0f;
    int   accent     = 0;      // Theme preset: 0 Liberty amber
    bool  animations = true;
    bool  blur       = false;  // frosted glass behind the menu
    int   language   = 0;      // 0 English, 1 Polish
};

// What the game tick last saw, for the menu to display. Copied under a lock.
struct LiveState {
    bool     scriptHook = false;   // our script thread has ticked at least once
    bool     inGame     = false;   // the player ped exists
    int      health     = 0;
    int      armour     = 0;
    int      wanted     = 0;
    bool     inVehicle  = false;
    int      vehHealth  = 0;       // body, 0..1000
    float    engHealth  = 0;       // engine, -4000..1000
    unsigned vehModel   = 0;       // model hash
    unsigned ticks      = 0;
    float    x = 0, y = 0, z = 0;  // player position
    float    heading    = 0;
    int      money      = 0;
    int      episode    = 0;       // 0 GTA IV, 1 TLAD, 2 TBoGT
    unsigned long long weapons = 0; // bit n: the player has weapon id n
    int      colour1    = -1;      // vehicle colours (carcols.dat indices)
    int      colour2    = -1;
    int      colour3    = -1;      // extra colours (accents: roof, stripes... depends on the model)
    int      colour4    = -1;
    int      hour       = 0;       // time of day
    int      minute     = 0;
    int      weather    = -1;      // current weather id
    unsigned pedModel   = 0;       // player model hash
    int      islands    = -1;      // GTA IV: islands opened so far (stat 363, 0-3); -1 in the episodes
    struct Component { signed char drawable, drawables, texture, textures; };
    Component comps[11] = {};      // outfit, see Game::kComponentNames
    int      prop[2]      = { -1, -1 };   // hat, glasses: current index, -1 none
    int      propCount[2] = { -1, -1 };   // known number of props for this model, -1 not known yet
    int      guards       = 0;     // bodyguards alive, plus ones still loading
    int      doorLock     = 0;     // vehicle door lock status (GET_CAR_DOOR_LOCK_STATUS): 1 unlocked, 2+ locked
};

extern Toggles g_toggles;

namespace Features {
void Queue(std::function<void()> fn);          // run on the next game (script) tick
void RunQueued();                              // script thread: run what the menu queued
LiveState Live();                              // copy of the latest snapshot
void SetLive(const LiveState& s);              // script thread

// Toasts can be raised from either thread; the menu shows them on its next frame.
void NotifyPush(const char* text);
void NotifyToggle(const char* label, bool on);
}
