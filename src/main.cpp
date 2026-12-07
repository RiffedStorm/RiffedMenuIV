// RiffedMenu IV - ImGui trainer for GTA IV: The Complete Edition, loaded as an .asi plugin.
#include <windows.h>
#include <MinHook.h>
#include "hooks.h"
#include "loader.h"
#include "log.h"
#include "sh_thread.h"
#include "version.h"

HMODULE g_module = nullptr;

static DWORD WINAPI InitThread(LPVOID)
{
    Log("RiffedMenu IV %s", RIFFED_VERSION);
    if (MH_Initialize() != MH_OK) { Log("MH_Initialize failed - aborting"); return 1; }

    Loader::Init();                       // the core (menu, features) before the first frame can arrive
    bool input  = Hooks::InstallInputHooks();
    bool render = Hooks::InstallRenderHooks();
    Log("Hooks: render=%d input=%d. Press F4 in game.", render, input);

    SHThread::SetTick(Loader::Tick);
    bool sh = SHThread::Init();
    Log("Game features %s", sh ? "ENABLED (ScriptHook)" : "DISABLED (ScriptHook unavailable)");
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = inst;
        DisableThreadLibraryCalls(inst);
        LogInit(inst);
        InstallCrashHandlers();
        if (HANDLE t = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr)) CloseHandle(t);
    }
    return TRUE;
}
