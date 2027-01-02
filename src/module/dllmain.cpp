// remuda_game.dll. All work happens on its own thread, and the DLL stays in the game until the game closes.
#include <windows.h>

#include <string>

#include "engine/build_id.h"
#include "module/module.h"
#include "module/start_options.h"

namespace {
std::filesystem::path PathOf(HMODULE module) {
  std::wstring path(MAX_PATH, L'\0');
  DWORD length = 0;
  while ((length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()))) == path.size()) path.resize(path.size() * 2);
  path.resize(length);
  return path;
}

DWORD WINAPI Work(void* self) {
  auto* image = reinterpret_cast<std::uint8_t*>(GetModuleHandleW(nullptr));
  const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(image + dos->e_lfanew);

  remuda::ModuleConfig config;
  config.image = image;
  config.image_size = nt->OptionalHeader.SizeOfImage;
  config.sites = remuda::Sites();
  config.supported_build = remuda::IsSupportedBuild(remuda::Sha256File(PathOf(nullptr)).value_or(""));
  config.process_id = GetCurrentProcessId();
  config.log = remuda::LogPath(PathOf(static_cast<HMODULE>(self)), config.process_id);
  const remuda::StartOptions options = remuda::ReadStartOptions(config.process_id);
  if (options.world) config.world = &remuda::RealGameData();
  if (options.session) config.session = &remuda::kRealSessionData;
  config.test_kill = options.test_kill;
  config.server = options.server;
  config.player_name = options.player_name;
  remuda::RunModule(config);
  remuda::WatchSaveGuard(config, [] {
    MessageBoxW(nullptr, L"Remuda cannot protect your saves any more.\n\nClose the game now. Do not save.", L"Remuda",
                MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
  });
  return 0;
}
}  // namespace

BOOL APIENTRY DllMain(HMODULE self, DWORD reason, void*) {
  if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(self);
    HANDLE thread = CreateThread(nullptr, 0, Work, self, 0, nullptr);
    if (!thread) return FALSE;
    CloseHandle(thread);
  }
  return TRUE;
}
