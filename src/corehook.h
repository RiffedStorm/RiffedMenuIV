#pragma once
// Hooks on GTAIV.exe functions owned by the core (MinHook). Installed on first use, all removed
// when the core unloads (hot reload or game exit), before its code goes away.
namespace CoreHook {

// Hooks the one match of `pattern` in the game's code. `original` receives the callable original.
// Logs and returns false if the pattern isn't unique or MinHook refuses.
bool Add(const char* name, const char* pattern, void* detour, void** original);
// Hooks a known address (a native handler from SH::Resolve, say).
bool AddAt(const char* name, void* target, void* detour, void** original);
void RemoveAll();

}
