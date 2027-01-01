// Stands in for remuda_game.dll in the launcher tests: it reports a good start and does nothing to the program.
#include <windows.h>

#include "engine/log.h"
#include "module/module.h"

namespace {
DWORD WINAPI Work(void* self) {
  wchar_t path[1024]{};
  GetModuleFileNameW(static_cast<HMODULE>(self), path, 1024);
  const DWORD id = GetCurrentProcessId();
  remuda::Log log(remuda::LogPath(path, id));
  HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, remuda::ReadyEventName(id).c_str());
  HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, remuda::StopEventName(id).c_str());
  log.Line("start build=ok sites=ok");
  SetEvent(ready);
  WaitForSingleObject(stop, INFINITE);
  log.Line("stop removed=1 saves=guarded");
  return 0;
}
}  // namespace

BOOL APIENTRY DllMain(HMODULE self, DWORD reason, void*) {
  if (reason == DLL_PROCESS_ATTACH) CloseHandle(CreateThread(nullptr, 0, Work, self, 0, nullptr));
  return TRUE;
}
