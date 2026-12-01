// Hang watchdog (see watchdog.cpp): logs the stacks of the watched threads when one stops making progress.
#pragma once
#include <windows.h>

namespace uxr::watchdog {
enum { kMain = 0, kRender = 1, kXr = 2, kMaxSlots = 4 };
void Start(DWORD hangMs);                  // starts the watcher thread
void Beat(int slot, const char* name);     // call from the watched thread whenever it makes progress
void Pause(int slot);                      // stop watching until the next Beat
void InstallCrashLogger();
bool HookExits(bool (*hook)(void* target, void* detour, void** orig));   // log ExitProcess / TerminateProcess(self) callers                 // logs faults in the mod (and a few in other modules) with stack
} // namespace uxr::watchdog
