// Stands in for remuda_game.dll in the launcher tests. It runs the real module on false game code.
// The event Local\\RemudaTestBreak-<pid> removes the save hook, as a protection of the game can do.
#include <windows.h>

#include <array>
#include <cstring>
#include <string>

#include "fake_code.h"
#include "module/module.h"
#include "module/start_options.h"

namespace {
DWORD WINAPI Work(void* self) {
  static FakeCode code(static_cast<int>(remuda::kSiteCount));
  static std::array<remuda::HookSite, remuda::kSiteCount> sites{};
  for (int i = 0; i < static_cast<int>(remuda::kSiteCount); ++i) {
    sites[i] = {remuda::Sites()[i].name, FakeCode::Rva(i), {}};
    std::memcpy(sites[i].expected.data(), code.At(i), 16);
  }
  wchar_t path[1024]{};
  GetModuleFileNameW(static_cast<HMODULE>(self), path, 1024);
  const DWORD id = GetCurrentProcessId();
  static HANDLE broken = CreateEventW(nullptr, TRUE, FALSE, (L"Local\\RemudaTestBreak-" + std::to_wstring(id)).c_str());
  const auto breaker = [](void*) -> DWORD {
    WaitForSingleObject(broken, INFINITE);
    code.WriteReturn(remuda::kWriteSave, 42);
    return 0;
  };
  CloseHandle(CreateThread(nullptr, 0, breaker, nullptr, 0, nullptr));
  // All values are 0 here, so the false game never shows its title.
  static constexpr remuda::GameData data{0x1a00, 0x1a08, 0x1a10, 0x1a18, 0x1a20};
  const remuda::StartOptions options = remuda::ReadStartOptions(id);
  // One check in an hour: the stop command must see the lost guard by itself.
  remuda::ModuleConfig config{code.Base(), FakeCode::Size(), sites, true, id, remuda::LogPath(path, id), std::chrono::hours(1), std::chrono::hours(1),
                     options.world ? &data : nullptr};
  config.server = options.server;
  config.player_name = options.player_name;
  remuda::RunModule(config);
  return 0;
}
}  // namespace

BOOL APIENTRY DllMain(HMODULE self, DWORD reason, void*) {
  if (reason == DLL_PROCESS_ATTACH) CloseHandle(CreateThread(nullptr, 0, Work, self, 0, nullptr));
  return TRUE;
}
