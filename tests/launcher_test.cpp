#include "launcher/launcher.h"

#include <doctest/doctest.h>
#include <windows.h>

#include <fstream>
#include <iterator>
#include <sstream>
#include <thread>

#include "module/module.h"
#include "module/module_state.h"
#include "temp_dir.h"

using namespace remuda;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {
fs::path Bin() {
  wchar_t path[1024]{};
  GetModuleFileNameW(nullptr, path, 1024);
  return fs::path(path).parent_path();
}

// Copies of the dummy game in a folder with a space and an accent. All copies end with the test.
struct Game {
  TempDir dir;
  fs::path folder = dir.path / L"Jeu de t\u00e9st";
  std::wstring exe = L"dummy-" + dir.path.filename().wstring() + L".exe";
  std::vector<HANDLE> processes;
  LauncherOptions options;
  std::ostringstream out;

  explicit Game(const wchar_t* dll = L"false_module.dll") {
    fs::create_directories(folder);
    fs::copy_file(Bin() / "dummy_game.exe", folder / exe);
    // A copy for each test, so that the logs do not mix.
    fs::create_directories(dir.path / "remuda");
    fs::copy_file(Bin() / dll, dir.path / "remuda" / dll);
    options.exe_name = exe;
    options.dll = dir.path / "remuda" / dll;
    options.is_supported = [](std::string_view) { return true; };
    options.game_timeout = 5s;
    options.window_timeout = 5s;
    options.ready_timeout = 10s;
  }
  ~Game() {
    for (HANDLE process : processes) {
      TerminateProcess(process, 0);
      WaitForSingleObject(process, 5000);
      CloseHandle(process);
    }
  }
  std::uint32_t Run(std::wstring arguments = L"") {
    std::wstring command = L"\"" + (folder / exe).wstring() + L"\" " + arguments;
    STARTUPINFOW startup{sizeof startup};
    PROCESS_INFORMATION info{};
    REQUIRE(CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &info));
    CloseHandle(info.hThread);
    processes.push_back(info.hProcess);
    return info.dwProcessId;
  }
  void WaitForEnd() { REQUIRE(WaitForSingleObject(processes.back(), 5000) == WAIT_OBJECT_0); }
  bool Running() const { return WaitForSingleObject(processes.back(), 0) == WAIT_TIMEOUT; }
  ExitCode Start() { return Launch(options, out); }
  bool Said(const std::string& text) const { return out.str().find(text) != std::string::npos; }
};
}  // namespace

TEST_CASE("the launcher starts the game and loads the module") {
  Game game;
  int starts = 0;
  game.options.start_game = [&] {
    ++starts;
    game.Run();
    return true;
  };
  CHECK(game.Start() == kLoaded);
  CHECK(game.Said("Remuda is loaded. The game cannot save until you restart it."));
  CHECK(game.Start() == kLoaded);  // a second start uses the game that runs
  CHECK(starts == 1);
}

TEST_CASE("the launcher asks for the direct start before the module starts") {
  Game game;
  game.options.start.world = true;
  const auto id = game.Run();
  REQUIRE(game.Start() == kLoaded);
  CHECK_FALSE(ReadStartOptions(id).world);  // the launcher does not keep the options
  std::ifstream file(LogPath(game.options.dll, id), std::ios::binary);
  const std::string log{std::istreambuf_iterator<char>(file), {}};
  CHECK(log.find("world=1") != std::string::npos);
}

TEST_CASE("a second load is found") {
  Game game;
  const auto id = game.Run();
  REQUIRE(WaitForVisibleWindow(id, 5s) == WindowResult::Visible);
  CHECK(LoadModule(id, game.options.dll) == LoadResult::Loaded);
  CHECK(LoadModule(id, game.options.dll) == LoadResult::AlreadyLoaded);
}

TEST_CASE("a game that closes before its window opens is reported") {
  Game game;
  game.Run(L"--no-window --exit-after-ms 400");
  CHECK(game.Start() == kGameClosed);
  CHECK(game.Said("The game closed before Remuda could load."));
}

TEST_CASE("a load into a program that ended is reported") {
  Game game;
  const auto id = game.Run(L"--exit-after-ms 1");
  game.WaitForEnd();
  CHECK(LoadModule(id, game.options.dll) == LoadResult::ProcessEnded);
}

TEST_CASE("a game without a window gives a time limit") {
  Game game;
  game.options.window_timeout = 300ms;
  game.Run(L"--no-window");
  CHECK(game.Start() == kGameNotStarted);
}

TEST_CASE("a game that does not start gives a time limit") {
  Game game;
  game.options.game_timeout = 300ms;
  CHECK(game.Start() == kGameNotStarted);
  game.options.start_game = [] { return false; };
  game.options.game_timeout = 60s;
  CHECK(game.Start() == kGameNotStarted);
}

TEST_CASE("two copies of the game are refused") {
  Game game;
  game.Run();
  game.Run();
  CHECK(FindProcesses(game.exe).size() == 2);
  CHECK(game.Start() == kTwoCopies);
}

TEST_CASE("other mods are refused and named") {
  Game game;
  for (const char* name : {"DINPUT8.dll", "a.ASI", "b.txt"}) std::ofstream(game.folder / name) << "x";
  CHECK(OtherMods(game.folder).size() == 2);
  game.Run();
  CHECK(game.Start() == kOtherMods);
  CHECK(game.Said("DINPUT8.dll"));
  CHECK(game.Said("a.ASI"));
}

TEST_CASE("a wrong build is refused before the load") {
  Game game;
  game.options.is_supported = IsSupportedBuild;
  game.Run();
  CHECK(game.Start() == kUnsupportedBuild);
  CHECK_FALSE(fs::exists(game.options.dll.parent_path() / "logs"));
}

TEST_CASE("the real module refuses a wrong program, and the program continues") {
  Game game(L"remuda_game.dll");
  game.Run();
  CHECK(game.Start() == kUnsupportedBuild);
  CHECK(game.Running());
  game.options.ready_timeout = 1s;
  CHECK(game.Start() == kUnsupportedBuild);  // the second answer comes from the log, with no wait
}

TEST_CASE("a module that is not there is reported") {
  Game game;
  game.Run();
  game.options.dll = game.dir.path / "nothing.dll";
  CHECK(game.Start() == kNotLoaded);
  CHECK(game.Said("Remuda could not load. See the log."));
}

TEST_CASE("Windows can refuse access") {
  CHECK(LoadModule(4, Bin() / "false_module.dll") == LoadResult::AccessDenied);  // 4 is always the Windows kernel
}

TEST_CASE("the stop command stops the module one time") {
  Game game;
  CHECK(StopModule(game.options, game.out) == kNothingToStop);
  game.Run();
  CHECK(StopModule(game.options, game.out) == kNothingToStop);
  REQUIRE(game.Start() == kLoaded);
  CHECK(StopModule(game.options, game.out) == kLoaded);
  CHECK(game.Said("Remuda stopped. The game cannot save until you restart it."));
  // Another start cannot load a module that stopped.
  CHECK(game.Start() == kNotLoaded);
}

TEST_CASE("the stop command tells the player if the guard is lost") {
  Game game;
  const auto id = game.Run();
  REQUIRE(game.Start() == kLoaded);
  HANDLE broken = CreateEventW(nullptr, TRUE, FALSE, (L"Local\\RemudaTestBreak-" + std::to_wstring(id)).c_str());
  SetEvent(broken);
  std::this_thread::sleep_for(300ms);
  CHECK(StopModule(game.options, game.out) == kNotLoaded);
  CHECK(game.Said("Remuda stopped, but it cannot protect your saves. Close the game now."));
  CloseHandle(broken);
}

TEST_CASE("without a log folder the module refuses, and the game can save") {
  Game game;
  std::ofstream(game.options.dll.parent_path() / "logs") << "a file in the place of the folder";
  game.Run();
  CHECK(game.Start() == kNotLoaded);
  CHECK_FALSE(game.Said("cannot save"));
}

TEST_CASE("a launcher from another folder finds the module that runs") {
  Game game;
  game.Run();
  REQUIRE(game.Start() == kLoaded);
  const auto other = game.dir.path / "other";
  fs::create_directories(other);
  fs::copy_file(game.options.dll, other / game.options.dll.filename());
  game.options.dll = other / game.options.dll.filename();
  CHECK(game.Start() == kLoaded);
}

TEST_CASE("two launchers at the same moment load one module") {
  Game game;
  game.Run();
  ExitCode codes[2] = {kUsage, kUsage};
  std::ostringstream outs[2];
  std::thread other([&] { codes[1] = Launch(game.options, outs[1]); });
  codes[0] = Launch(game.options, outs[0]);
  other.join();
  CHECK(codes[0] == kLoaded);
  CHECK(codes[1] == kLoaded);
}

TEST_CASE("a module that does not answer gives a warning about saves") {
  Game game;
  game.Run();
  // A Windows DLL stands in for a module that never reports.
  game.options.dll = L"C:\\Windows\\System32\\version.dll";
  game.options.ready_timeout = 300ms;
  CHECK(game.Start() == kNotLoaded);
  CHECK(game.Said("Restart the game before you save."));
}

TEST_CASE("the launcher reports each stage until the player is in the world") {
  Game game;
  std::vector<LaunchStage> stages;
  game.options.start.world = true;
  const auto id = game.Run();
  // The test plays the part of the game, after the module is ready.
  game.options.on_stage = [&](LaunchStage stage) { stages.push_back(stage); };
  ExitCode expected = kLoaded;
  std::vector<LaunchStage> end;
  StartStage last = StartStage::None;
  SUBCASE("success") {
    last = StartStage::InWorld;
    end = {LaunchStage::InWorld};
  }
  SUBCASE("failure") {
    last = StartStage::Failed;
    expected = kStartFailed;
  }
  std::thread play([&] {
    for (int i = 0; i < 100 && ReadModuleState(id).status != ModuleStatus::Running; ++i) std::this_thread::sleep_for(100ms);
    ModuleState* state = CreateModuleState(id);
    for (const StartStage stage : {StartStage::Intro, StartStage::World, StartStage::Session, last}) {
      std::this_thread::sleep_for(400ms);
      if (state) state->stage = stage;
    }
  });
  CHECK(game.Start() == expected);
  play.join();
  std::vector<LaunchStage> all{LaunchStage::Game, LaunchStage::Module, LaunchStage::Intro, LaunchStage::World, LaunchStage::Session};
  all.insert(all.end(), end.begin(), end.end());
  CHECK((stages == all));
}

TEST_CASE("the launcher stops to wait when the game closes or the world never starts") {
  Game game;
  game.options.start.world = true;
  game.options.on_stage = [](LaunchStage) {};
  SUBCASE("closed") {
    game.Run(L"--exit-after-ms 2500");
    CHECK(game.Start() == kGameClosed);
  }
  SUBCASE("never") {
    game.Run();
    game.options.world_timeout = 300ms;
    CHECK(game.Start() == kStartFailed);
    CHECK(game.Said("too long"));
  }
}

TEST_CASE("the game does not start when no server answers") {
  Game game;
  bool started = false;
  game.options.start_game = [&] { return started = true; };
  game.options.server = "no-such-name.invalid:30120";
  CHECK(game.Start() == kNoServer);
  CHECK(game.Said("There is no server with this address"));
  CHECK_FALSE(started);
}
