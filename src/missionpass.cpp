// Mission pass / fail. Runs on the script thread, between the game's own script threads, so the
// mission thread is never mid-instruction when we change it.
//
// Fail: every mission script calls HAS_DEATHARREST_EXECUTED once at the start. That native saves a
// resume point in the thread (GtaThread +0x88 pc, +0x8C frame, +0x90 stack; 0 = none). When the
// player dies or is arrested the game (GTAIV.exe 0xB81A40) jumps the thread back there and pushes
// "true" as the native's result, so the script runs its own fail cleanup. We do the same jump.
//
// Pass: no shared hook. Each mission either checks a "passed" flag in its main loop or has a final
// stage in its main switch that registers the pass. Those script variables (statics, at the bottom
// of the thread's stack, +0x58) were taken per mission from the decompiled scripts
// (github.com/0x52617665/GTAIVMissionScripts, tools/passtable.py); each entry also lists statics that
// main() sets to fixed values, which must match before we write anything (catches other script versions).
//
// Instant pass where possible: 27 scripts still check Rockstar's debug key S (IS_KEYBOARD_KEY_PRESSED /
// JUST_PRESSED(31)) and call their own pass routine on it (tools/skeys.py). Those natives are hooked
// (handler(ctx): ctx+0 result ptr, ctx+8 args) and answer "pressed" to the mission thread only, for
// a moment. If the script never asked within 3 s, the table entry above is used instead.
#include "game.h"
#include "features.h"
#include "i18n.h"
#include "corehook.h"
#include "log.h"
#include "scripthook.h"
#include "mem.h"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <string>
#include <vector>

namespace Game {
namespace {

constexpr int kPc = 0x10, kFp = 0x14, kSp = 0x18, kState = 0x0C, kStack = 0x58;
constexpr int kSavedPc = 0x88, kSavedFp = 0x8C, kSavedSp = 0x90;

struct Check { int index; uint32_t value; };
struct PassEntry { const char* script; int var; int value; Check checks[3]; };

// var = value passes the mission. "flag" entries use 1, "stage" entries the final stage's number.
const PassEntry kPass[] = {
    { "bell2", 3294, 13, { { 1180, 0x42B40000 }, { 1181, 0x40A00000 }, { 1182, 0x41C80000 } } },   // stage
    { "bell3m", 1092, 6, { { 2, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "bell5", 646, 1, { { 104, 0x00000003 }, { 123, 0xFFFFFFFF }, { 137, 0x43160000 } } },   // flag
    { "bell6", 737, 10, { { 74, 0x00000003 }, { 93, 0xFFFFFFFF }, { 107, 0x43160000 } } },   // stage
    { "bell7", 98, 99, { { 122, 0x41200000 }, { 123, 0x41200000 }, { 809, 0x42B40000 } } },   // stage
    { "bernie1", 98, 99, { { 122, 0x41200000 }, { 123, 0x41200000 }, { 359, 0x42B40000 } } },   // stage
    { "bernie2", 2842, 1, { { 122, 0x41200000 }, { 123, 0x41200000 }, { 138, 0x00000003 } } },   // flag
    { "brucie1", 1959, 6, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "brucie2", 575, 5, { { 2, 0x00000003 }, { 217, 0xFFFFFFFF }, { 231, 0x43160000 } } },   // stage
    { "brucie3a", 579, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "brucie3b", 481, 4, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "brucie5m", 637, 1, { { 0, 0x000000E1 }, { 1, 0x3F6D9168 }, { 2, 0x3C656042 } } },   // stage
    { "cia1", 2412, 1, { { 104, 0x00000003 }, { 123, 0xFFFFFFFF }, { 137, 0x43160000 } } },   // flag
    { "cia3", 718, 5, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "cia4", 734, 3, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "derrick1", 1453, 1, { { 2, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "derrick2", 1137, 8, { { 2, 0x00000003 }, { 226, 0xFFFFFFFF }, { 240, 0x43160000 } } },   // stage
    { "derrick3", 524, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "dwayne1", 736, 13, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "elizabeta1", 578, 1, { { 10, 0x00000003 }, { 29, 0xFFFFFFFF }, { 43, 0x43160000 } } },   // flag
    { "elizabeta2", 567, 3, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "elizabeta3", 541, 4, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "elizabeta4", 521, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "faustin1", 683, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "faustin2", 602, 24, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "faustin3", 595, 1, { { 108, 0x00000003 }, { 127, 0xFFFFFFFF }, { 141, 0x43160000 } } },   // flag
    { "faustin4", 2465, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "faustin5", 481, 8, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "faustin6", 530, 6, { { 2, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "finale1b", 1025, 9, { { 119, 0x00000003 }, { 138, 0xFFFFFFFF }, { 152, 0x43160000 } } },   // stage
    { "finale1c", 566, 7, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "finale2", 2977, 1, { { 1032, 0x42B40000 }, { 1033, 0x40A00000 }, { 1034, 0x41C80000 } } },   // flag
    { "francis1", 609, 6, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "francis2a", 571, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "francis2b", 604, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "francis3", 789, 1, { { 2, 0x00000003 }, { 153, 0x42C80000 }, { 154, 0x41280000 } } },   // flag
    { "francis4", 595, 4, { { 2, 0x00000003 }, { 217, 0xFFFFFFFF }, { 231, 0x43160000 } } },   // stage
    { "francis5", 882, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "francis6", 98, 99, { { 122, 0x41200000 }, { 123, 0x41200000 }, { 138, 0x00000003 } } },   // stage
    { "gambetti1", 558, 7, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "gambetti2", 1660, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "gambetti3", 853, 8, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "gerry2", 2987, 1, { { 2, 0x00000003 }, { 214, 0x3F800000 }, { 391, 0x00000063 } } },   // flag
    { "gerry3a", 501, 1, { { 2, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "gerry4", 600, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "gerry5", 825, 1, { { 2, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "jacob1", 98, 99, { { 122, 0x41200000 }, { 123, 0x41200000 }, { 138, 0x00000003 } } },   // stage
    { "jacob2", 753, 1, { { 104, 0x00000003 }, { 123, 0xFFFFFFFF }, { 137, 0x43160000 } } },   // flag
    { "jimmy1", 743, 16, { { 183, 0x00000003 }, { 202, 0xFFFFFFFF }, { 209, 0x43160000 } } },   // stage
    { "jimmy2", 1479, 7, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "jimmy3", 570, 4, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "jimmy4", 879, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "manny1", 785, 14, { { 362, 0x42C80000 }, { 363, 0x41280000 }, { 364, 0x3F000000 } } },   // stage
    { "manny2", 485, 10, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "manny3", 597, 8, { { 190, 0x41200000 }, { 191, 0x41200000 }, { 200, 0xFFFFFFFF } } },   // stage
    { "michelle1", 959, 12, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "packie1", 732, 1, { { 104, 0x00000003 }, { 123, 0xFFFFFFFF }, { 137, 0x43160000 } } },   // flag
    { "packie2", 554, 9, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "packie3", 741, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "playboy2", 678, 1, { { 2, 0x00000003 }, { 217, 0xFFFFFFFF }, { 231, 0x43160000 } } },   // flag
    { "playboy3", 795, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "playboy4", 567, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "ray1", 648, 1, { { 149, 0x42C80000 }, { 150, 0x41280000 }, { 151, 0x3F000000 } } },   // flag
    { "ray2", 578, 13, { { 98, 0xFFFFFFFF }, { 112, 0x00000003 }, { 131, 0xFFFFFFFF } } },   // stage
    { "ray3", 2772, 1, { { 108, 0x00000003 }, { 127, 0xFFFFFFFF }, { 141, 0x43160000 } } },   // flag
    { "ray4", 520, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "ray5", 924, 1, { { 165, 0x42B40000 }, { 166, 0x40A00000 }, { 167, 0x41C80000 } } },   // flag
    { "ray6", 2386, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "roman1", 489, 2, { { 0, 0xFFFFFFFF }, { 14, 0x00000003 }, { 33, 0xFFFFFFFF } } },   // stage
    { "roman10m", 553, 3, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "roman11", 481, 5, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "roman12", 657, 1, { { 104, 0x00000003 }, { 123, 0xFFFFFFFF }, { 137, 0x43160000 } } },   // flag
    { "roman13", 741, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "roman14", 694, 1, { { 104, 0x00000003 }, { 123, 0xFFFFFFFF }, { 137, 0x43160000 } } },   // flag
    { "roman2", 500, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "roman3", 497, 6, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "roman4", 1389, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "roman5", 492, 5, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "roman6", 673, 15, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "roman7", 1755, 14, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "roman9", 481, 6, { { 100, 0x00000003 }, { 123, 0xFFFFFFFF }, { 137, 0x43160000 } } },   // stage
    { "vlad1", 2431, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
    { "vlad2", 824, 12, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "vlad3", 556, 5, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // stage
    { "vlad4", 2177, 1, { { 6, 0x00000003 }, { 25, 0xFFFFFFFF }, { 39, 0x43160000 } } },   // flag
};

const char* const kDebugSkip[] = {
    "bell7", "bernie1", "bernie2", "bernie3", "brucie2", "brucie5m", "cia1", "cia3", "cia4", "derrick2", "elizabeta1",
    "elizabeta2", "elizabeta4", "faustin2", "faustin5", "francis1", "francis4", "francis6", "gambetti1", "jacob1",
    "jacob2", "jimmy3", "packie2", "playboy2", "roman11", "roman3", "roman9",
};

struct NativeCtx { uint32_t* result; int argc; uint32_t* args; };
using NativeFn = void(__cdecl*)(NativeCtx*);
NativeFn g_keyPressed = nullptr, g_keyJust = nullptr;
void** g_curThread = nullptr;                 // the script thread running right now (GTAIV.exe global)
std::atomic<void*> g_skipThread{ nullptr };   // the mission thread that gets the "S" press
std::atomic<DWORD> g_skipUntil{ 0 };
std::atomic<int>   g_skipReads{ 0 };          // times the mission asked while armed
std::atomic<bool>  g_justGiven{ false };
bool g_keyHooks = false;
std::string g_fallbackScript;                 // script thread only
DWORD g_fallbackAt = 0;

std::atomic<int> g_dCalls{ 0 }, g_dKey31{ 0 }, g_dOurThread{ 0 };   // diagnostics while armed
std::atomic<int> g_dLastKey{ -1 };
std::atomic<void*> g_dLastCur{ nullptr };

void Diag(NativeCtx* c, int key)
{
    if (!g_skipThread.load(std::memory_order_relaxed) || GetTickCount() >= g_skipUntil.load(std::memory_order_relaxed)) return;
    g_dCalls.fetch_add(1);
    (void)c;
    g_dLastKey = key;
    if (key == 31) g_dKey31.fetch_add(1);
    void* cur = g_curThread ? *g_curThread : nullptr;
    g_dLastCur = cur;
    if (cur == g_skipThread.load()) g_dOurThread.fetch_add(1);
}

bool Armed()
{
    void* t = g_skipThread.load(std::memory_order_relaxed);
    return t && g_curThread && *g_curThread == t && GetTickCount() < g_skipUntil.load(std::memory_order_relaxed);
}

void __cdecl KeyPressedHook(NativeCtx* c)
{
    // The result is written over the arguments (same buffer), so the key is read first.
    int key = c && c->args ? (int)c->args[0] : -1;
    g_keyPressed(c);
    Diag(c, key);
    if (key == 31 && Armed()) {
        g_skipReads.fetch_add(1, std::memory_order_relaxed);
        if (!g_justGiven.exchange(true)) *c->result = 1;   // once: a held key would run the pass routine every frame
    }
}

void __cdecl KeyJustHook(NativeCtx* c)
{
    // The result is written over the arguments (same buffer), so the key is read first.
    int key = c && c->args ? (int)c->args[0] : -1;
    g_keyJust(c);
    Diag(c, key);
    if (key == 31 && Armed()) {
        g_skipReads.fetch_add(1, std::memory_order_relaxed);
        if (!g_justGiven.exchange(true)) *c->result = 1;
    }
}

// HAS_DEATHARREST_EXECUTED's handler starts `call A`; A starts `call B`; B is `jmp C`; C is
// `mov eax, [current thread]; ret`. Followed byte by byte, every step checked.
void** FindCurrentThreadGlobal()
{
    auto follow = [](uint8_t* p, uint8_t op) -> uint8_t* {
        if (!p || !Mem::Readable(p, 5) || p[0] != op) return nullptr;
        return p + 5 + *(int32_t*)(p + 1);
    };
    uint8_t* h = (uint8_t*)SH::Resolve("HAS_DEATHARREST_EXECUTED");
    uint8_t* a = follow(h, 0xE8);
    uint8_t* b = follow(a, 0xE8);
    uint8_t* c = follow(b, 0xE9);
    if (!c || !Mem::Readable(c, 6) || c[0] != 0xA1 || c[5] != 0xC3) return nullptr;
    void** g = *(void***)(c + 1);
    return Mem::Readable(g, 4) ? g : nullptr;
}

bool InstallKeyHooks()
{
    static bool tried = false;
    if (tried) return g_keyHooks;
    tried = true;
    // scrThread::Run swaps the current thread in: `mov esi,[cur]; mov eax,[edi+10]; push [edi+8]; mov [esp+30],esi; mov [cur],edi`.
    // (The getter chain from HAS_DEATHARREST_EXECUTED didn't check out at runtime: something patches it.)
    if (uint8_t* p = Mem::Find("current script thread", "8B 35 ? ? ? ? 8B 47 10 FF 77 08 89 74 24 30 89 3D")) {
        void** g = *(void***)(p + 2);
        if (Mem::Readable(g, 4) && *(void***)(p + 18) == g) g_curThread = g;
    }
    if (!g_curThread) g_curThread = FindCurrentThreadGlobal();
    if (!g_curThread) { Log("Mission pass: current script thread not found, debug skip off"); return false; }
    g_keyHooks = CoreHook::AddAt("debug key S (pressed)", SH::Resolve("IS_KEYBOARD_KEY_PRESSED"), (void*)&KeyPressedHook, (void**)&g_keyPressed) &&
                 CoreHook::AddAt("debug key S (just pressed)", SH::Resolve("IS_KEYBOARD_KEY_JUST_PRESSED"), (void*)&KeyJustHook, (void**)&g_keyJust);
    return g_keyHooks;
}

MissionResult PassByTable(uint8_t* t, const std::string& name);

uint8_t* MissionThread(std::string* name)
{
    std::vector<Mem::ScriptThread> v;
    if (!Mem::Threads(v)) return nullptr;
    for (const Mem::ScriptThread& t : v)
        if (t.onMission && t.state != 2 && t.state != 3 && Mem::Readable(t.ptr, kSavedSp + 4)) {
            if (name) *name = t.name;
            return (uint8_t*)t.ptr;
        }
    return nullptr;
}

uint32_t& U32(uint8_t* t, int off) { return *(uint32_t*)(t + off); }

} // namespace

MissionResult MissionFail()
{
    std::string name;
    uint8_t* t = MissionThread(&name);
    if (!t) return MissionResult::NoMission;
    uint32_t pc = U32(t, kSavedPc), fp = U32(t, kSavedFp), sp = U32(t, kSavedSp);
    uint32_t* stack = (uint32_t*)(uintptr_t)U32(t, kStack);
    if (!pc || !stack || !Mem::Readable(stack + sp, 4)) {
        Log("Mission fail: %s has no death/arrest resume point (pc %X)", name.c_str(), pc);
        return MissionResult::Unsupported;
    }
    Log("Mission fail: %s jumps from pc %X to its death/arrest handler at %X", name.c_str(), U32(t, kPc), pc);
    U32(t, kPc) = pc;
    U32(t, kFp) = fp;
    U32(t, kSp) = sp;
    stack[sp] = 1;                       // HAS_DEATHARREST_EXECUTED() returns true
    U32(t, kSp) = sp + 1;
    if (U32(t, kState) == 1) U32(t, kState) = 0;
    U32(t, kSavedPc) = U32(t, kSavedFp) = U32(t, kSavedSp) = 0;
    return MissionResult::Done;
}

MissionResult MissionPass()
{
    std::string name;
    uint8_t* t = MissionThread(&name);
    if (!t) return MissionResult::NoMission;
    bool debugKey = false;
    for (const char* n : kDebugSkip) debugKey |= _stricmp(n, name.c_str()) == 0;
    if (debugKey && InstallKeyHooks()) {
        g_skipReads = 0;
        g_justGiven = false;
        g_dCalls = g_dKey31 = g_dOurThread = 0;
        Log("Mission pass: mission thread %p, current-thread global %p", (void*)t, (void*)g_curThread);
        g_skipUntil = GetTickCount() + 1500;          // the first read within this window gets one "pressed"
        g_skipThread = t;
        g_fallbackScript = name;
        g_fallbackAt = GetTickCount() + 3000;
        Log("Mission pass: %s gets its debug skip key", name.c_str());
        return MissionResult::Done;
    }
    return PassByTable(t, name);
}

void TickMissionPass()
{
    if (!g_fallbackAt || GetTickCount() < g_fallbackAt) return;
    g_fallbackAt = 0;
    g_skipThread = nullptr;
    int reads = g_skipReads.load();
    std::string name;
    uint8_t* t = MissionThread(&name);
    Log("Mission pass: debug skip read %d times by %s%s", reads, g_fallbackScript.c_str(),
        t && name == g_fallbackScript ? " (still running)" : " (ended)");
    Log("Mission pass: while armed %d key calls, %d with key 31, %d from the mission thread (last key %d, last thread %p)",
        g_dCalls.load(), g_dKey31.load(), g_dOurThread.load(), g_dLastKey.load(), g_dLastCur.load());
    if (!reads && t && name == g_fallbackScript) {
        MissionResult r = PassByTable(t, name);
        if (r != MissionResult::Done) Features::NotifyPush(T("This mission can't be passed from the menu"));
    }
}

namespace {
MissionResult PassByTable(uint8_t* t, const std::string& name)
{
    const PassEntry* e = nullptr;
    for (const PassEntry& p : kPass)
        if (_stricmp(p.script, name.c_str()) == 0) { e = &p; break; }
    if (!e) {
        Log("Mission pass: no entry for %s", name.c_str());
        return MissionResult::Unsupported;
    }
    uint32_t* statics = (uint32_t*)(uintptr_t)U32(t, kStack);
    int need = e->var;
    for (const Check& c : e->checks) need = std::max(need, c.index);
    if (!statics || !Mem::Readable(statics, (need + 1) * 4)) return MissionResult::Unsupported;
    for (const Check& c : e->checks) {
        if (!c.index && !c.value) continue;
        if (statics[c.index] != c.value) {
            Log("Mission pass: %s check failed (static %d is %08X, expected %08X) - different script version?",
                name.c_str(), c.index, statics[c.index], c.value);
            return MissionResult::Unsupported;
        }
    }
    Log("Mission pass: %s static %d %d -> %d", name.c_str(), e->var, (int)statics[e->var], e->value);
    statics[e->var] = (uint32_t)e->value;
    return MissionResult::Done;
}
} // namespace

} // namespace Game
