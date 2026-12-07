#include "loader.h"
#include "core_api.h"
#include "hooks.h"
#include "log.h"
#include "sh_thread.h"
#include <string>

// Hot reload (dev builds). build.sh drops a new RiffedMenuIV\RiffedMenuIV-core.dll next to the
// running game. The render thread notices the new file (checked twice a second, swapped once
// it has stopped changing), asks the old core to save its state and release ImGui and its D3D
// objects, unloads it and loads the new one. Windows locks a loaded DLL, so we always load a
// copy from RiffedMenuIV\hot\ and the real file stays free to overwrite.
//
// The script thread calls the core under a shared lock; the swap takes it exclusively, so a
// game tick never runs inside a core that is being unloaded. Frame/Reset calls come from the
// render thread, which is also the thread doing the swap.
namespace {

const CoreApi* g_core = nullptr;
SRWLOCK        g_lock = SRWLOCK_INIT;

void HostLog(const char* line) { LogWrite(line); }
bool HostSHLoaded() { return SHThread::Loaded(); }

HostApi g_host = {
    kCoreApiVersion, HostLog, nullptr, Hooks::TakeInput, Hooks::MouseMsgsLive, Hooks::SetMenuOpen, HostSHLoaded,
#ifdef RIFFED_SINGLE_FILE
    false,
#else
    true,
#endif
};

#ifndef RIFFED_SINGLE_FILE
HMODULE     g_dll = nullptr;
std::string g_loadedCopy;
FILETIME    g_loadedStamp{};         // write time of the core file we loaded
FILETIME    g_pendingStamp{};        // a newer one seen at the last check, waiting to settle
DWORD       g_lastCheck = 0;
int         g_generation = 0;

std::string CoreDir()  { return GameDir() + "RiffedMenuIV\\"; }
std::string CorePath() { return CoreDir() + "RiffedMenuIV-core.dll"; }
std::string HotDir()   { return CoreDir() + "hot\\"; }

bool Stamp(FILETIME* out)
{
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExA(CorePath().c_str(), GetFileExInfoStandard, &a)) return false;
    *out = a.ftLastWriteTime;
    return true;
}

bool Same(const FILETIME& a, const FILETIME& b) { return CompareFileTime(&a, &b) == 0; }

void CleanHotDir()
{
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((HotDir() + "*.dll").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do DeleteFileA((HotDir() + fd.cFileName).c_str());   // fails harmlessly for a copy still loaded
    while (FindNextFileA(h, &fd));
    FindClose(h);
}

bool LoadCore()
{
    FILETIME stamp{};
    if (!Stamp(&stamp)) { Log("Core: %s not found - the menu is off", CorePath().c_str()); return false; }
    CreateDirectoryA(CoreDir().c_str(), nullptr);
    CreateDirectoryA(HotDir().c_str(), nullptr);
    std::string copy = HotDir() + "core-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(++g_generation) + ".dll";
    g_loadedStamp = stamp;                // even if this build is broken, wait for the next one
    if (!CopyFileA(CorePath().c_str(), copy.c_str(), FALSE)) { Log("Core: copying it to %s failed (%lu)", copy.c_str(), GetLastError()); return false; }
    HMODULE dll = LoadLibraryA(copy.c_str());
    if (!dll) { Log("Core: LoadLibrary failed (%lu)", GetLastError()); DeleteFileA(copy.c_str()); return false; }
    auto init = (RiffedCoreInit_t)GetProcAddress(dll, "RiffedCore_Init");
    const CoreApi* api = init ? init(&g_host) : nullptr;
    if (!api || api->version != kCoreApiVersion) {
        Log("Core: %s - restart the game to update the loader too", init ? "interface version mismatch" : "RiffedCore_Init missing");
        FreeLibrary(dll);
        DeleteFileA(copy.c_str());
        return false;
    }
    g_dll = dll;
    g_loadedCopy = copy;
    g_core = api;
    Log("Core: loaded build #%d (%s)", g_generation, copy.c_str());
    return true;
}

void Reload()
{
    DWORD t0 = GetTickCount();
    AcquireSRWLockExclusive(&g_lock);     // waits for a game tick that is running right now
    bool open = false;
    if (g_core) g_core->Unload(&open);
    g_core = nullptr;
    if (g_dll) { FreeLibrary(g_dll); g_dll = nullptr; DeleteFileA(g_loadedCopy.c_str()); }
    if (LoadCore()) g_core->Resume(open);
    else Hooks::SetMenuOpen(false);       // no menu: give the input back to the game
    ReleaseSRWLockExclusive(&g_lock);
    Log("Core: hot reload %s in %lu ms", g_core ? "done" : "FAILED", GetTickCount() - t0);
}

void CheckForNewCore()
{
    DWORD now = GetTickCount();
    if (now - g_lastCheck < 500) return;
    g_lastCheck = now;
    FILETIME stamp{};
    if (!Stamp(&stamp) || Same(stamp, g_loadedStamp)) return;
    if (Same(stamp, g_pendingStamp)) Reload();   // unchanged for half a second: the copy is complete
    else g_pendingStamp = stamp;
}
#endif

} // namespace

namespace Loader {

void Init()
{
    g_host.gameDir = GameDir().c_str();
#ifdef RIFFED_SINGLE_FILE
    g_core = RiffedCore_Init(&g_host);
    Log("Core: built in (single-file build)");
#else
    CleanHotDir();
    AcquireSRWLockExclusive(&g_lock);
    LoadCore();
    ReleaseSRWLockExclusive(&g_lock);
#endif
}

void Frame(IDirect3DDevice9* dev, HWND hwnd, bool insideScene)
{
#ifndef RIFFED_SINGLE_FILE
    CheckForNewCore();
#endif
    if (g_core) g_core->Frame(dev, hwnd, insideScene);
}

void BeforeReset() { if (g_core) g_core->BeforeReset(); }
void AfterReset()  { if (g_core) g_core->AfterReset(); }

void Tick()
{
    if (!TryAcquireSRWLockShared(&g_lock)) return;   // a swap is in progress: skip this frame
    if (g_core) g_core->Tick();
    ReleaseSRWLockShared(&g_lock);
}

void Status(unsigned* ticks, bool* inGame)
{
    *ticks = 0; *inGame = false;
    if (!TryAcquireSRWLockShared(&g_lock)) return;
    if (g_core) g_core->Status(ticks, inGame);
    ReleaseSRWLockShared(&g_lock);
}

}
