#pragma once

namespace Hooks {
bool InstallRenderHooks();   // IDirect3DDevice9::Present / Reset / EndScene, through the device vtable
bool InstallInputHooks();    // DirectInput + cursor + raw input, so the game ignores input while the menu is open
}
