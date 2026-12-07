#pragma once
#include <string>

// Update check (as in RiffedMenu for San Andreas): asks GitHub for the latest release a few
// seconds after the game starts, then every 30 minutes if allowed. Runs on its own thread.
namespace Update {
void Start();
void Stop();                  // hot reload: the thread lives in the core DLL, so it must end before unloading
bool Available();             // a newer release than this build exists
std::string Latest();         // tag of the newest release once known
void OpenReleasePage();
}
