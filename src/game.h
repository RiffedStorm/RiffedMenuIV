#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Game features. Everything here except the vehicle table runs on ScriptHook's script thread
// (Game::Tick, and the lambdas the menu queues with Features::Queue).
namespace Game {

struct VehicleEntry { const char* model; const char* name; int category; };

extern const char* const kVehicleCategories[];
extern const int kVehicleCategoryCount;
extern const VehicleEntry kVehicles[];
extern const int kVehicleCount;

uint32_t Hash(const char* text);          // the game's model/name hash (Jenkins one-at-a-time, lower case)
const VehicleEntry* VehicleByHash(uint32_t hash);

void Tick();                              // once per game frame

// The player as the current tick sees it (script thread). 0 / -1 when there is none.
int PlayerPed();
int PlayerIndex();
int PlayerVehicle();
bool GameFocused();                       // the game window is in front and the menu is closed
void StartTeleportTo(float x, float y, float z, bool exactZ, const char* doneMessage);

// Map blips (script thread). GET_FIRST/NEXT_BLIP_INFO_ID walk the blips of one sprite.
struct BlipInfo { int blip, sprite, type, colour, entity; float x, y, z; };
enum BlipType { kBlipCar = 1, kBlipChar = 2, kBlipObject = 3, kBlipCoord = 4 };
void ScanBlips(std::vector<BlipInfo>& out);
bool FriendlyBlipColour(int colour);       // blue and green: partners, friends

// Missions tab (mission.cpp).
void TickMission();                       // friendlies, cutscene skip, mission name
void TeleportToObjective();
void KillMissionEnemies();
enum class MissionResult { Done, NoMission, Unsupported };
MissionResult MissionPass();               // sets the mission's own "passed" flag / final stage (85 story missions)
MissionResult MissionFail();
void TickMissionPass();
// Mission replay (missionreplay.cpp). Titles are filled on the script thread (game text).
void ReplayTitles(std::vector<std::string>& out, std::string& status);
bool ReplayBusy();
void StartReplay(int index, bool keepStory);
void TickReplay();                    // script tick: falls back to the table if the debug skip wasn't taken               // runs the mission's own death/arrest fail path (any mission)
const char* MissionName();                // script name of the running mission ("" none), any thread

// Drunk (game.cpp), weapon tuning (weapontune.cpp), aimbot (combat.cpp).
void TickDrunk();
void TickWeaponTuning();
void RestoreWeaponTuning();               // put the game's own weapon data back (core unload)
namespace Combat {
void Tick();
// The aimbot's current target point while the player aims at someone (any thread; false if none).
// The shot hook sends the player's shots there.
bool TargetPoint(float* out);
// For the aim area circle (render thread): aiming a gun right now, a target picked, the camera's FOV.
struct Overlay { bool aiming = false; bool locked = false; float camFov = 0; };
Overlay GetOverlay();
// The rendered camera (script thread): position, unit forward vector, vertical field of view in degrees.
bool GameView(float* pos, float* fwd, float* fovDeg);
}

// ESP: boxes, health and distance drawn over the characters around you (esp.cpp).
namespace Esp {
void Tick();            // script thread: collects who to draw and the camera
void Draw();            // render thread
}

// Actions, called from queued lambdas (script thread).
void FullHealth();
void FullArmour();
void SetWanted(int stars);
void RepairVehicle();
void FlipVehicle();
void SpawnVehicle(const char* model, bool inside);   // waits for the model over the next frames
void TeleportToWaypoint();
// exactZ: land at z once the area has loaded; otherwise find the ground. heading < 0: keep it.
void TeleportTo(float x, float y, float z, bool exactZ, float heading);
void SetMoney(int amount);
void BoostVehicle();
void BoostVehicleHold();   // small push, called repeatedly while the boost key is held
void SetCarColour(int slot, int colour);  // slot 0 primary, 1 secondary, 2-3 extra (accent) colours
void CleanVehicle();
void Ragdoll();                           // the player falls over for a few seconds
void EnterNearestVehicle();               // on foot: warp into the closest vehicle as the driver
void SetDoors(bool open);                 // all doors, bonnet and boot
void SetTyres(bool burst);                // all tyres
void LockVehicle(bool locked);
enum ClearWhat { kClearCars, kClearPeople, kClearPolice };
void ClearArea(int what);                 // around the player, 80 m

// Weapons. GTA IV holds one weapon per type: a new one replaces the one of the same type.
// Episode weapons reuse ids 21-41, so each entry says which game it belongs to.
enum WeaponCat { kMelee, kHandgun, kShotgun, kSMG, kRifle, kSniper, kHeavy, kThrown, kSpecial, kWeaponCatCount };
struct WeaponEntry { int id; const char* name; int cat; int episode; };   // episode: -1 any, 0 IV, 1 TLAD, 2 TBoGT
extern const WeaponEntry kWeapons[];
extern const int kWeaponCount;
extern const char* const kWeaponCategories[];
void GiveWeapon(int id, bool select);
void GivePack(int pack);                  // 0 gangster, 1 military
void RemoveAllWeapons();
void RefillAmmo();

// Outfit. Clothes are the ped model's components (GTA.PedComponent ids 0-10); each has a
// number of styles (drawables) and colours (textures) that depends on the model.
constexpr int kComponentCount = 11;
extern const char* const kComponentNames[];
void SetComponent(int comp, int drawable, int texture);
void RandomOutfit();
// Props: anchor 0 hat/helmet, 1 glasses. index -1 removes it. No native gives the number of props a
// model has, so the setter reads the result back: when the game didn't take the index, that's the end.
void SetPedProp(int anchor, int index);
void DefaultOutfit();                     // the model's default clothes; the story character: the clothes he last wore
// Player models. ChangeModel keeps weapons, health and armour; it waits for the model over the next frames.
struct SkinEntry { const char* model; const char* name; int cat; int episode; };   // episode as WeaponEntry
extern const char* const kSkinCategories[];
extern const int kSkinCategoryCount;
extern const SkinEntry kSkins[];
extern const int kSkinCount;
void ChangeModel(const char* model);      // nullptr: back to the episode's own player (Niko, Johnny, Luis)
const SkinEntry* SkinByHash(uint32_t hash);

// Bodyguards: armed followers in the player's group (set up like Dwayne's backup in the story).
constexpr int kMaxBodyguards = 7;
void AddBodyguard(uint32_t model, const std::vector<int>& weapons);   // waits for the model over the next frames; first weapon in hand
void DismissBodyguards();                         // they leave the group and walk off
int  BodyguardCount();                            // alive + still loading
bool IsBodyguard(int ped);
// Where a character is, also inside a vehicle (GET_CHAR_COORDINATES doesn't follow them there: the
// vehicle's position is used). Returns true if they're in a vehicle.
bool CharPosition(int ped, float* out);
// Every character around: the ped pool plus the occupants of every vehicle (some drivers and
// passengers don't turn up in the ped pool scan). No duplicates; the player is left out.
void CollectPeds(std::vector<int>& out);
// Police: ped type 6, a police model (crews of helicopters/vans report other types) or sitting in a police vehicle.
bool IsCop(int ped);

// The game's car paint palette, read from common\data\carcols.dat (index = colour id).
struct CarColour { unsigned char r, g, b; };
const std::vector<CarColour>& CarPalette();
constexpr int kMaxMoney = 999999999;                // waits for the area to load over the next frames
void SetTime(int hour, int minute);
// GTA IV only (the episodes have nothing locked): what the story does when the last island opens.
constexpr int kIslandCount = 3;           // stat 363 counts opened islands: 3 = all
void OpenIslands();
void SetWeather(int id);

// Weathers the menu offers (the game's ids 0-7; 8 and 9 repeat 0 and 2).
struct WeatherEntry { int id; const char* name; };
extern const WeatherEntry kWeathers[];
extern const int kWeatherCount;

}
