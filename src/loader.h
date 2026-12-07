#pragma once
#include <d3d9.h>

// Loads the core and forwards the game's calls to it (see core_api.h). In dev builds the core
// is a separate DLL that is swapped as soon as a new build lands (hot reload).
namespace Loader {
void Init();                                                   // init thread: load the core
void Frame(IDirect3DDevice9* dev, HWND hwnd, bool insideScene);  // render thread, once per frame
void BeforeReset();
void AfterReset();
void Tick();                                                   // ScriptHook script thread
void Status(unsigned* scriptTicks, bool* inGame);              // any thread
}
