#include "scripthook.h"
#include "log.h"
#include <windows.h>
#include <set>
#include <string>

// Calls a native handler as cdecl fn(ctx) and restores ESP from EBP afterwards, so a handler
// that pops its own argument can't unbalance our stack.
__asm__(".text\n"
        ".globl _sh_call_native\n"
        "_sh_call_native:\n"
        "  push %ebp\n"
        "  mov  %esp, %ebp\n"
        "  push 12(%ebp)\n"
        "  call *8(%ebp)\n"
        "  mov  %ebp, %esp\n"
        "  pop  %ebp\n"
        "  ret\n");

namespace {

// MSVC member functions are __thiscall (this in ECX, callee pops the rest).
using Ctor_t          = void*(__attribute__((thiscall)) *)(void* self);
using RegisterThread_t = void(__cdecl*)(void* thread);
using GetNative_t     = void*(__cdecl*)(const char* name);
using GetController_t = void*(__cdecl*)();
using RunTick_t       = void(__attribute__((thiscall)) *)(void* self);

GetNative_t g_getNative = nullptr;
bool        g_loaded = false;
void      (*g_tick)() = nullptr;
volatile LONG g_ticks = 0;

// ScriptThread as ScriptHook lays it out (from its constructor): vtable, then the internal
// fiber thread that runs it. The padding is slack in case the real class is larger.
//
// Its vtable has 5 slots. Slot 1 is RunScript, whose default body loops until the thread is
// killed: call slot 0 (RunTick), then yield the fiber until the next frame. So replacing
// slot 0 gives us one call per game frame, on the game's script thread. Slot 4 is the
// deleting destructor; ours is a no-op because the object is static, not heap memory.
struct FakeScriptThread {
    void** vtable;
    void*  fiberThread;
    unsigned char pad[56];
};
FakeScriptThread g_thread;   // static: ScriptHook names the thread's owner module from this address
void*            g_vtable[5];

void __attribute__((thiscall)) OurRunTick(void*)
{
    LONG n = InterlockedIncrement(&g_ticks);
    if (n == 1) Log("ScriptHook: our script thread is running (thread %lu)", GetCurrentThreadId());
    if (g_tick) g_tick();
}

void* __attribute__((thiscall)) OurDeletingDtor(void* self, unsigned) { return self; }

FARPROC Export(HMODULE m, const char* name)
{
    FARPROC p = GetProcAddress(m, name);
    if (!p) Log("ScriptHook: export missing: %s", name);
    return p;
}

} // namespace

namespace SH {

bool Loaded() { return g_loaded; }
void SetTick(void (*fn)()) { g_tick = fn; }

void* Resolve(const char* name)
{
    void* p = g_getNative ? g_getNative(name) : nullptr;
    static std::set<std::string> reported;
    if (!p && reported.insert(name).second) Log("Native not found: %s", name);
    return p;
}

bool Init()
{
    // AdvancedHook / ScriptHookDotNet normally pull ScriptHook.dll in; wait a little for that
    // so the Complete Edition patch has applied, then load it ourselves if nobody did.
    HMODULE sh = nullptr;
    for (int i = 0; i < 100 && !(sh = GetModuleHandleA("ScriptHook.dll")); ++i) Sleep(100);
    if (!sh) {
        sh = LoadLibraryA("ScriptHook.dll");
        Log("ScriptHook: loaded it ourselves -> %p", sh);
    }
    if (!sh) { Log("ScriptHook: ScriptHook.dll not found in the game folder - game features are off"); return false; }

    auto ctor      = (Ctor_t)Export(sh, "??0ScriptThread@@QAE@XZ");
    auto vtbl      = (void**)Export(sh, "??_7ScriptThread@@6B@");
    auto runScript = (void*)Export(sh, "?RunScript@ScriptThread@@MAEXXZ");
    auto reg       = (RegisterThread_t)Export(sh, "?RegisterThread@ScriptHookManager@@SAXPAVScriptThread@@@Z");
    auto ctrl      = (GetController_t)Export(sh, "?GetController@ScriptHookManager@@SAPAVIScriptHookController@@XZ");
    g_getNative    = (GetNative_t)Export(sh, "?GetNativeAddress@Game@@SAPAXPBD@Z");
    if (!ctor || !vtbl || !runScript || !reg || !ctrl || !g_getNative) return false;

    // Sanity-check the layout we rely on before touching anything.
    if (vtbl[1] != runScript) {
        Log("ScriptHook: unexpected ScriptThread vtable (slot 1 %p, RunScript %p) - not registering", vtbl[1], runScript);
        return false;
    }

    // The controller exists once ScriptHook has recognised the game version.
    void* controller = nullptr;
    for (int i = 0; i < 600 && !(controller = ctrl()); ++i) Sleep(100);
    if (!controller) { Log("ScriptHook: never initialised (unsupported game version without the CE patch?)"); return false; }

    ctor(&g_thread);
    if (!g_thread.fiberThread) { Log("ScriptHook: ScriptThread constructor failed"); return false; }
    for (int i = 0; i < 5; ++i) g_vtable[i] = vtbl[i];
    g_vtable[0] = (void*)OurRunTick;
    g_vtable[4] = (void*)OurDeletingDtor;
    g_thread.vtable = g_vtable;

    reg(&g_thread);
    g_loaded = true;
    Log("ScriptHook: registered our script thread (ScriptHook.dll at %p, controller %p)", sh, controller);
    return true;
}

}
