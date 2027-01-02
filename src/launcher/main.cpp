// remuda-launch.exe [--json] [--world] [--session] [--test-kill] [--wait-only] [--stop]
#include <windows.h>
#include <shellapi.h>

#include <iostream>
#include <sstream>
#include <string_view>

#include "launcher/json_lines.h"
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

int Run(int argc, wchar_t** argv) {
  remuda::LauncherOptions options;
  options.dll = OwnFolder() / "remuda_game.dll";
  options.start_game = StartThroughSteam;
  bool stop = false, json = false;
  for (int i = 1; i < argc; ++i) {
    const std::wstring_view argument = argv[i];
    if (argument == L"--wait-only") {
      options.start_game = nullptr;
    } else if (argument == L"--json") {
      json = true;
    } else if (argument == L"--world") {
      options.start.world = true;
    } else if (argument == L"--session") {
      options.start.world = options.start.session = true;
    } else if (argument == L"--test-kill") {
      options.start.test_kill = true;
    } else if (argument == L"--stop") {
      stop = true;
    } else {
      std::cout << "Usage: remuda-launch.exe [--json] [--world] [--session] [--wait-only] [--stop]\n";
      return remuda::kUsage;
    }
  }
  if (json) {
    // For the launcher window: one line of JSON for each stage, and one for the result.
    options.on_stage = [](remuda::LaunchStage stage) { std::cout << remuda::StageLine(Name(stage)) << std::flush; };
    std::ostringstream text;
    const remuda::ExitCode code = stop ? remuda::StopModule(options, text) : remuda::Launch(options, text);
    std::cout << remuda::ResultLine(code, text.str()) << std::flush;
    return code;
  }
  if (stop) return remuda::StopModule(options, std::cout);
  std::cout << "Remuda waits for the game.\n" << std::flush;
  return remuda::Launch(options, std::cout);
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  const int code = Run(argc, argv);
  // After a double-click, the window closes with the program. Let the player read the message first.
  DWORD processes[2]{};
  if (GetConsoleProcessList(processes, 2) == 1) {
    std::cout << "Press Enter to close this window.\n" << std::flush;
    std::cin.get();
  }
  return code;
}
