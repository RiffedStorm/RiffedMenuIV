#pragma once
#include <cstdint>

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

// Actions, called from queued lambdas (script thread).
void FullHealth();
void FullArmour();
void SetWanted(int stars);
void RepairVehicle();
void FlipVehicle();
void SpawnVehicle(const char* model, bool inside);   // waits for the model over the next frames

}
