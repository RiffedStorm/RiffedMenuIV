#pragma once

// Loader side of the ScriptHook bridge (see scripthook.h for the background): builds our
// ScriptThread and registers it, so the game calls our tick once per frame on its script
// thread. The thread lives as long as the game, so it stays in the loader across hot reloads;
// the tick forwards to whichever core is loaded. Native calls live in the core (scripthook.cpp).
namespace SHThread {
bool Init();                       // wait for ScriptHook and register our thread; logs what fails
bool Loaded();                     // our thread is registered
void SetTick(void (*fn)());        // called once per game frame from the script thread
}
