#include <windows.h>

#include <string>

#include "client/client.h"
#include "client/fault_log.h"

namespace {

std::filesystem::path FolderOf(HMODULE module) {
  std::wstring path(32768, L'\0');
  path.resize(GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size())));
  return std::filesystem::path(path).parent_path();
}

// The game's program as it is laid out in memory.
std::span<const uint8_t> GameImage() {
  const auto* base = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
  const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
  return {base, nt->OptionalHeader.SizeOfImage};
}

DWORD WINAPI ClientThread(void* module) {
  const std::wstring pid = std::to_wstring(GetCurrentProcessId());

  // Only one client per game, even if a second copy is loaded from another folder. The handle is
  // kept open on purpose, for as long as the game runs.
  CreateMutexW(nullptr, FALSE, (L"Local\\RemudaClient-" + pid).c_str());
  if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;

  remuda::ClientConfig config;
  config.image = GameImage();
  config.sites = remuda::Sites();
  config.logFile = FolderOf(static_cast<HMODULE>(module)) / L"logs" / (L"client-" + pid + L".log");
  config.stop = CreateEventW(nullptr, TRUE, FALSE, (L"Local\\RemudaStop-" + pid).c_str());
  config.ready = CreateEventW(nullptr, TRUE, FALSE, (L"Local\\RemudaReady-" + pid).c_str());
  config.host = CreateEventW(nullptr, FALSE, FALSE, (L"Local\\RemudaHost-" + pid).c_str());
  config.kill = CreateEventW(nullptr, FALSE, FALSE, (L"Local\\RemudaKill-" + pid).c_str());
  if (config.stop && config.ready && config.host) remuda::RunClient(config);
  return 0;
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(module);
    // Stay loaded until the game ends, because the hooks point into this library.
    HMODULE pinned = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                       reinterpret_cast<LPCWSTR>(module), &pinned);
    // Do the real work on another thread: very little is allowed while a library is loading.
    if (HANDLE thread = CreateThread(nullptr, 0, ClientThread, module, 0, nullptr)) {
      CloseHandle(thread);
    }
  } else if (reason == DLL_PROCESS_DETACH) {
    remuda::LogGameExit();
  }
  return TRUE;
}
