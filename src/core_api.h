#pragma once
#include <windows.h>
#include <d3d9.h>

// The boundary between the two halves of RiffedMenu IV.
//
//   Loader (RiffedMenuIV.asi): never changes while the game runs. Owns everything that is hard
//     or unsafe to undo: the D3D9 vtable hooks, the input hooks, the window procedure, the
//     ScriptHook script thread, the log file and the crash handlers.
//   Core (RiffedMenuIV\RiffedMenuIV-core.dll in dev builds): everything else - ImGui, the menu,
//     features, config, translations, theme. The loader can swap it while the game runs
//     (hot reload, see loader.cpp). In the single-file release build both halves are linked
//     into one .asi and the loader calls RiffedCore_Init directly.
//
// The core reaches the loader only through HostApi and never keeps pointers it gets from it
// beyond what is listed here. Bump kCoreApiVersion whenever either struct changes.
constexpr int kCoreApiVersion = 1;

struct QueuedMsg { UINT msg; WPARAM wp; LPARAM lp; bool ctrl, shift, alt; };

struct HostApi {
    int         version;
    void      (*LogLine)(const char* line);                    // one formatted line into RiffedMenuIV.log
    const char* gameDir;                                      // game root, trailing backslash
    size_t    (*TakeInput)(QueuedMsg* out, size_t max);        // window input queued since the last call
    bool      (*MouseMsgsLive)();                              // the window gets real mouse messages (Windows)
    void      (*SetMenuOpen)(bool open);                       // the core reports the menu state every frame
    bool      (*ScriptHookLoaded)();                           // our script thread is registered
    bool        hotReload;                                    // dev build: this core can be swapped
};

struct CoreApi {
    int   version;
    void (*Frame)(IDirect3DDevice9* dev, HWND hwnd, bool insideScene);   // render thread, once per game frame
    void (*BeforeReset)();                                              // render thread, around IDirect3DDevice9::Reset
    void (*AfterReset)();
    void (*Tick)();                                                     // ScriptHook script thread, once per game frame
    void (*Status)(unsigned* scriptTicks, bool* inGame);                // for the loader's watchdog
    void (*Unload)(bool* menuWasOpen);                                  // render thread: save state, release everything
    void (*Resume)(bool menuOpen);                                      // right after a hot reload
};

extern "C" const CoreApi* RiffedCore_Init(const HostApi* host);
using RiffedCoreInit_t = const CoreApi* (*)(const HostApi*);
