#include <windows.h>

#include <shellapi.h>

#include <cstdio>
#include <string_view>

#include "core/build_id.h"
#include "launcher/launcher.h"

namespace {

std::filesystem::path OwnFolder() {
  std::wstring path(32768, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
  return std::filesystem::path(path).parent_path();
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  bool waitOnly = false;
  bool stop = false;
  bool host = false;
  for (int i = 1; i < argc; ++i) {
    const std::wstring_view argument = argv[i];
    if (argument == L"--wait-only") {
      waitOnly = true;
    } else if (argument == L"--stop") {
      stop = true;
    } else if (argument == L"--host") {
      host = true;
    } else {
      std::puts(
          "usage: remuda-launch [--wait-only | --host | --stop]\n"
          "  --wait-only  wait for a game that you start yourself\n"
          "  --host       host a session in the running game; needs remuda-server\n"
          "  --stop       take Remuda's hooks out of the running game");
      return remuda::kFailed;
    }
  }

  remuda::LaunchOptions options;
  options.clientDll = OwnFolder() / L"remuda_client.dll";
  options.isSupported = remuda::IsSupportedBuild;
  options.print = [](const std::string& line) {
    std::puts(line.c_str());
    std::fflush(stdout);
  };
  if (!waitOnly) {
    // Steam starts the game, with its own ownership check, exactly as its Play button does.
    options.startGame = [] {
      ShellExecuteW(nullptr, L"open", L"steam://rungameid/2668510", nullptr, nullptr,
                    SW_SHOWNORMAL);
    };
  }

  const UINT codePage = GetConsoleOutputCP();
  SetConsoleOutputCP(CP_UTF8);
  const int code = stop   ? remuda::RunStop(options)
                   : host ? remuda::RunHost(options)
                          : remuda::RunLauncher(options);
  SetConsoleOutputCP(codePage);
  return code;
}
