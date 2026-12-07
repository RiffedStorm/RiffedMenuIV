#pragma once
#include <windows.h>
#include <string>

// Logging + crash capture. Everything lands next to the ASI in the game root:
//   RiffedMenuIV.log        - plain-text log (flushed every line, tailed by build_and_run.sh)
//   RiffedMenuIV-crash.dmp  - minidump written by the unhandled-exception filter

void LogInit(HMODULE self);
void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void InstallCrashHandlers();

void LogWrite(const char* line);                               // loader: one finished line into the file
void LogAttach(void (*sink)(const char*), const char* gameDir); // core: send lines to the loader instead

const std::string& GameDir();   // game root, with trailing backslash
