// remuda-launch.exe [--wait-only] [--stop]
#include <windows.h>
#include <shellapi.h>

#include <iostream>
#include <string_view>

#include "launcher/launcher.h"

namespace {
std::filesystem::path OwnFolder() {
  std::wstring path(32768, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
  return std::filesystem::path(path).parent_path();
}

bool StartThroughSteam() {
  const auto result = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", L"steam://rungameid/2668510", nullptr, nullptr, SW_SHOWNORMAL));
  return result > 32;
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  remuda::LauncherOptions options;
  options.dll = OwnFolder() / "remuda_game.dll";
  options.start_game = StartThroughSteam;
  bool stop = false;
  for (int i = 1; i < argc; ++i) {
    const std::wstring_view argument = argv[i];
    if (argument == L"--wait-only") {
      options.start_game = nullptr;
    } else if (argument == L"--stop") {
      stop = true;
    } else {
      std::cout << "Usage: remuda-launch.exe [--wait-only] [--stop]\n";
      return remuda::kUsage;
    }
  }
  if (stop) return remuda::StopModule(options, std::cout);
  std::cout << "Remuda waits for the game.\n" << std::flush;
  return remuda::Launch(options, std::cout);
}
