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

#include "core_api.h"

extern const HostApi* g_host;

namespace SH {

bool Loaded() { return g_host && g_host->ScriptHookLoaded(); }

void* Resolve(const char* name)
{
    using GetNative_t = void*(__cdecl*)(const char* name);
    static GetNative_t getNative = nullptr;
    if (!getNative)
        if (HMODULE sh = GetModuleHandleA("ScriptHook.dll"))
            getNative = (GetNative_t)GetProcAddress(sh, "?GetNativeAddress@Game@@SAPAXPBD@Z");
    void* p = getNative ? getNative(name) : nullptr;
    static std::set<std::string> reported;
    if (!p && reported.insert(name).second) Log("Native not found: %s", name);
    return p;
}

}
