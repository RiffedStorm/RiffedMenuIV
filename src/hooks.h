#pragma once
#include "core_api.h"

// Loader side: D3D9 render hooks and input hooks (see hooks.cpp).
namespace Hooks {
bool InstallRenderHooks();   // IDirect3DDevice9::Present / Reset / EndScene, through the device vtable
bool InstallInputHooks();    // DirectInput + cursor + raw input, so the game ignores input while the menu is open

// For the core, through HostApi.
size_t TakeInput(QueuedMsg* out, size_t max);
bool   MouseMsgsLive();
void   SetMenuOpen(bool open);
}
