#include "corehook.h"
#include "log.h"
#include "mem.h"
#include <MinHook.h>
#include <windows.h>
#include <vector>

namespace CoreHook {
namespace {
std::vector<void*> g_targets;
bool g_ownMinHook = false;     // dev build: this core's own MinHook copy (the release build shares the loader's)
bool g_inited = false;
}

bool Add(const char* name, const char* pattern, void* detour, void** original)
{
    uint8_t* at = Mem::Find(name, pattern);
    if (!at) return false;
    return AddAt(name, at, detour, original);
}

bool AddAt(const char* name, void* target, void* detour, void** original)
{
    uint8_t* at = (uint8_t*)target;
    if (!at) return false;
    if (!g_inited) {
        MH_STATUS s = MH_Initialize();
        if (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED) { Log("Hooks: MinHook init failed (%s)", MH_StatusToString(s)); return false; }
        g_ownMinHook = s == MH_OK;
        g_inited = true;
    }
    MH_STATUS s = MH_CreateHook(at, detour, original);
    if (s == MH_OK) s = MH_EnableHook(at);
    if (s != MH_OK) {
        Log("Hooks: couldn't hook %s (%s)", name, MH_StatusToString(s));
        MH_RemoveHook(at);
        return false;
    }
    g_targets.push_back(at);
    Log("Hooks: %s hooked at +%X", name, (unsigned)(at - (uint8_t*)GetModuleHandleA(nullptr)));
    return true;
}

void RemoveAll()
{
    if (g_targets.empty() && !g_ownMinHook) return;
    for (void* t : g_targets) MH_DisableHook(t);
    if (!g_targets.empty()) Sleep(50);   // a game thread inside a detour gets out before this core goes away
    for (void* t : g_targets) MH_RemoveHook(t);
    g_targets.clear();
    if (g_ownMinHook) { MH_Uninitialize(); g_ownMinHook = false; }
    g_inited = false;
}

}
