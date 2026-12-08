#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Direct access to GTA IV's memory, for what no native can do (lists of every character,
// the camera's angles, weapon data, the script engine's threads).
//
// Addresses are found when the core loads, by searching GTAIV.exe's code for byte patterns
// (the same ones FusionFix uses for the Complete Edition, checked against 1.2.0.59). A pattern
// that isn't found exactly once leaves its feature switched off and logged - never a guess.
namespace Mem {

void Init();                        // pattern scan, once per core load (logs what it found)
std::string Summary();              // "pools, threads, weapons" or what's missing, for Diagnostics

// rage::fwBasePool. A handle is (slot << 8) | the slot's reference byte; the high bit of the
// flag byte marks a free slot.
struct Pool {
    uint8_t* storage;
    uint8_t* flags;
    int32_t  size;
    int32_t  itemSize;
    int32_t  firstFree;
    int32_t  used;
};
Pool* PedPool();                    // nullptr until the game made it (or the pattern wasn't found)
Pool* VehiclePool();
Pool* CamPool();
void* PoolSlot(Pool* p, int i);      // the object in slot i, nullptr if free
int   PoolHandle(Pool* p, int i);    // script handle of slot i
void* FromHandle(Pool* p, int handle);

// Script engine threads (rage::scrThread). Layout from FusionFix.
struct ScriptThread { std::string name; uint32_t id; int state; bool onMission; void* ptr; };
bool Threads(std::vector<ScriptThread>& out);   // false when the thread list isn't available
std::string MissionScript();        // the running script flagged as a mission, "" when none

// Script globals (rage::scrProgram::ms_pGlobals): the story's variables.
uint32_t* Globals();
uint32_t  GlobalsCount();           // in 4-byte slots

// CWeaponInfo[60], 0x110 bytes each (layout from IV-SDK, checked when the core loads).
constexpr int kWeaponInfoCount = 60;
uint8_t* WeaponInfo(int id);        // nullptr if unknown or the table didn't check out
bool     WeaponInfoOk();

// The one match of a byte pattern ("8B 3D ? ? ? ?") in GTAIV.exe's code, nullptr (logged) otherwise.
uint8_t* Find(const char* name, const char* pattern);

// Reads that can't crash: the range must be committed, readable memory.
bool Readable(const void* p, size_t n);

}
