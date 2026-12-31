#include "launcher/launcher.h"

#include <doctest/doctest.h>

#include <windows.h>

#include <aclapi.h>

#include <algorithm>
#include <fstream>
#include <memory>
#include <thread>

#include "launcher/game_process.h"
#include "support.h"

using namespace remuda;
using namespace std::chrono_literals;

namespace {

std::filesystem::path Dll() { return BinFolder() / "remuda_client.dll"; }

// A folder with its own copy of the dummy game. The launcher finds programs by name, so the name
// holds this program's ID: another test run at the same time must not find it.
struct GameFolder {
  explicit GameFolder(const std::wstring& name)
      : folder(name),
        exeName(name + L"-" + std::to_wstring(GetCurrentProcessId()) + L".exe") {
    std::filesystem::copy(BinFolder() / "dummy_game.exe", folder.Path() / exeName);
  }
  std::unique_ptr<ChildProcess> Start(const std::vector<std::wstring>& arguments = {}) const {
    return std::make_unique<ChildProcess>(folder.Path() / exeName, arguments);
  }
  void AddFile(const std::wstring& name) const { std::ofstream(folder.Path() / name) << "x"; }
  TempFolder folder;
  std::wstring exeName;
};

struct Launch {
  explicit Launch(const GameFolder& game) {
    options.gameExe = game.exeName;
    options.clientDll = Dll();
    options.isSupported = [](std::string_view) { return true; };
    options.print = [this](const std::string& line) { output += line + "\n"; };
    options.startTimeout = 5s;
    options.restartGrace = 300ms;
    options.windowSteady = 100ms;
  }
  bool Said(const std::string& text) const { return output.find(text) != std::string::npos; }
  LaunchOptions options;
  std::string output;
};

// Takes away every right to the program, as a protected program would.
void Lock(const ChildProcess& process) {
  ACL empty;
  REQUIRE(InitializeAcl(&empty, sizeof(empty), ACL_REVISION));
  REQUIRE(SetSecurityInfo(process.Handle(), SE_KERNEL_OBJECT,
                          DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, nullptr,
                          nullptr, &empty, nullptr) == ERROR_SUCCESS);
}

}  // namespace

TEST_CASE("every copy of a running program is found, whatever the letter case") {
  GameFolder game(L"RemudaFind");
  CHECK(FindProcesses(game.exeName).empty());
  auto one = game.Start();
  auto two = game.Start();
  std::wstring otherCase = game.exeName;
  CharUpperW(otherCase.data());
  REQUIRE(otherCase != game.exeName);
  CHECK(FindProcesses(otherCase).size() == 2);
}

TEST_CASE("the program path keeps spaces and accents") {
  GameFolder game(L"Jeu de t\u00e9st");
  auto process = game.Start();
  const auto path = ProgramPath(process->Pid());
  REQUIRE(path);
  CHECK(std::filesystem::equivalent(*path, game.folder.Path() / game.exeName));
}

TEST_CASE("waiting for the main window") {
  GameFolder game(L"RemudaWindow");
  SUBCASE("it appears late") {
    auto process = game.Start({L"--window-after-ms", L"300", L"--title", L"The game"});
    CHECK_FALSE(WaitForMainWindow(process->Pid(), 50ms, 0ms).has_value());
    CHECK(WaitForMainWindow(process->Pid(), 5s, 100ms) == L"The game [RemudaDummyGame]");
  }
  SUBCASE("the program ends first") {
    auto process = game.Start({L"--exit-after-ms", L"1"});
    REQUIRE(process->WaitForExit(5s));
    const auto begin = std::chrono::steady_clock::now();
    CHECK_FALSE(WaitForMainWindow(process->Pid(), 5s, 0ms).has_value());
    CHECK(std::chrono::steady_clock::now() - begin < 2s);
  }
  SUBCASE("a window that soon goes away does not count") {
    auto process = game.Start({L"--splash-ms", L"300", L"--window-after-ms", L"1000", L"--title",
                               L"The game"});
    CHECK_FALSE(WaitForMainWindow(process->Pid(), 1000ms, 600ms).has_value());
    CHECK(WaitForMainWindow(process->Pid(), 5s, 100ms) == L"The game [RemudaDummyGame]");
  }
  SUBCASE("a small box does not count") {
    auto process = game.Start({L"--size", L"200"});
    CHECK_FALSE(WaitForMainWindow(process->Pid(), 500ms, 0ms).has_value());
  }
}

TEST_CASE("other mods are listed, and ordinary files are not") {
  GameFolder game(L"RemudaMods");
  CHECK(OtherMods(game.folder.Path()).empty());
  game.AddFile(L"DInput8.dll");
  game.AddFile(L"Promo.ASI");
  game.AddFile(L"bink2w64.dll");
  game.AddFile(L"asi.txt");
  auto mods = OtherMods(game.folder.Path());
  std::sort(mods.begin(), mods.end());
  CHECK(mods == std::vector<std::wstring>{L"DInput8.dll", L"Promo.ASI"});
}

TEST_CASE("loading the client") {
  GameFolder game(L"Remuda l\u00f6ad test");
  auto process = game.Start();
  REQUIRE(WaitForMainWindow(process->Pid(), 5s, 0ms).has_value());

  SUBCASE("works once, and a second try is recognised") {
    CHECK(LoadClient(process->Pid(), Dll()) == LoadResult::Loaded);
    // The dummy is not the game, so the client must say no.
    CHECK(WaitForClient(process->Pid(), Dll(), 5s) == ClientAnswer::WrongVersion);
    CHECK(LoadClient(process->Pid(), Dll()) == LoadResult::AlreadyLoaded);
    CHECK(process->Running());
  }
  SUBCASE("works from a folder with spaces and accents") {
    TempFolder folder(L"Dossier \u00e9l\u00e8ve");
    std::filesystem::copy(Dll(), folder.Path());
    const auto copy = folder.Path() / "remuda_client.dll";
    CHECK(LoadClient(process->Pid(), copy) == LoadResult::Loaded);
    CHECK(WaitForClient(process->Pid(), copy, 5s) == ClientAnswer::WrongVersion);
    process.reset();
  }
  SUBCASE("a missing client is a failure") {
    CHECK(LoadClient(process->Pid(), game.folder.Path() / "none.dll") == LoadResult::Failed);
    CHECK(process->Running());
  }
  SUBCASE("a program that refuses access is left alone") {
    Lock(*process);
    CHECK(LoadClient(process->Pid(), Dll()) == LoadResult::AccessDenied);
    CHECK(process->Running());
  }
  SUBCASE("a program that has ended") {
    TerminateProcess(process->Handle(), 0);
    REQUIRE(process->WaitForExit(5s));
    CHECK(LoadClient(process->Pid(), Dll()) == LoadResult::ProcessEnded);
    CHECK(WaitForClient(process->Pid(), Dll(), 5s) == ClientAnswer::ProcessEnded);
  }
}

TEST_CASE("the launcher starts the game itself and reports a client that refuses") {
  GameFolder game(L"RemudaStart");
  Launch launch(game);
  std::unique_ptr<ChildProcess> process;
  launch.options.startGame = [&] { process = game.Start({L"--window-after-ms", L"200"}); };
  CHECK(RunLauncher(launch.options) == kWrongVersion);
  CHECK(launch.Said("This version of the game isn't supported yet. Remuda did not load."));
  REQUIRE(process);
  CHECK(process->Running());
}

TEST_CASE("an unknown build is never touched") {
  GameFolder game(L"RemudaBuild");
  auto process = game.Start();
  Launch launch(game);
  std::string seen;
  launch.options.isSupported = [&](std::string_view sha) { seen = sha; return false; };
  CHECK(RunLauncher(launch.options) == kWrongVersion);
  CHECK(seen.size() == 64);
  CHECK(LoadClient(process->Pid(), Dll()) == LoadResult::Loaded);  // so it was not loaded before
}

TEST_CASE("other mods stop the launcher and are named") {
  GameFolder game(L"RemudaOther");
  game.AddFile(L"dinput8.dll");
  auto process = game.Start();
  Launch launch(game);
  CHECK(RunLauncher(launch.options) == kOtherMods);
  CHECK(launch.Said(
      "Other mods are in the game folder: dinput8.dll. Move them out and start again."));
}

TEST_CASE("two games stop the launcher") {
  GameFolder game(L"RemudaTwo");
  auto one = game.Start();
  auto two = game.Start();
  Launch launch(game);
  CHECK(RunLauncher(launch.options) == kTwoGames);
}

TEST_CASE("a game that never starts") {
  GameFolder game(L"RemudaNever");
  Launch launch(game);
  launch.options.startTimeout = 200ms;
  CHECK(RunLauncher(launch.options) == kGameDidNotStart);
}

TEST_CASE("a game that closes before its window") {
  GameFolder game(L"RemudaClose");
  auto process = game.Start({L"--window-after-ms", L"60000"});
  Launch launch(game);
  std::unique_ptr<ChildProcess> second;
  SUBCASE("and stays closed") {
    std::thread closer([&] { Sleep(400); TerminateProcess(process->Handle(), 0); });
    CHECK(RunLauncher(launch.options) == kGameClosed);
    closer.join();
  }
  SUBCASE("and comes back, as Rockstar's launcher may do") {
    launch.options.restartGrace = 5s;
    std::thread closer([&] {
      Sleep(400);
      TerminateProcess(process->Handle(), 0);
      Sleep(300);
      second = game.Start();
    });
    CHECK(RunLauncher(launch.options) == kWrongVersion);  // it reached the client in the new one
    closer.join();
  }
}

TEST_CASE("a game that refuses access") {
  GameFolder game(L"RemudaLocked");
  auto process = game.Start();
  Launch launch(game);
  // Lock it after the build check, which needs to read the program's path.
  launch.options.isSupported = [&](std::string_view) { Lock(*process); return true; };
  CHECK(RunLauncher(launch.options) == kAccessDenied);
  CHECK(launch.Said("Windows refused access to the game. Remuda did not load."));
}

TEST_CASE("stop asks a loaded client to take its hooks out") {
  GameFolder game(L"RemudaStop");
  Launch launch(game);
  CHECK(RunStop(launch.options) == kNotLoaded);
  auto process = game.Start();
  CHECK(RunStop(launch.options) == kNotLoaded);

  // Stands in for the event a running client creates.
  const auto name = L"Local\\RemudaStop-" + std::to_wstring(process->Pid());
  HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, name.c_str());
  CHECK(RunStop(launch.options) == kLoaded);
  CHECK(WaitForSingleObject(stop, 0) == WAIT_OBJECT_0);
  CloseHandle(stop);
}

TEST_CASE("host asks a loaded client to host") {
  GameFolder game(L"RemudaHost");
  Launch launch(game);
  CHECK(RunHost(launch.options) == kNotLoaded);
  auto process = game.Start();
  CHECK(RunHost(launch.options) == kNotLoaded);
  CHECK(launch.Said("Remuda is not loaded."));

  const auto name = L"Local\\RemudaHost-" + std::to_wstring(process->Pid());
  HANDLE host = CreateEventW(nullptr, FALSE, FALSE, name.c_str());
  CHECK(RunHost(launch.options) == kLoaded);
  CHECK(WaitForSingleObject(host, 0) == WAIT_OBJECT_0);
  CloseHandle(host);
}

TEST_CASE("the client's log decides the answer once it says it is ready") {
  GameFolder game(L"RemudaAnswer");
  auto process = game.Start();
  const auto pid = std::to_wstring(process->Pid());
  const auto dll = game.folder.Path() / "remuda_client.dll";
  std::filesystem::create_directories(game.folder.Path() / "logs");
  const auto logFile = game.folder.Path() / "logs" / (L"client-" + pid + L".log");
  std::ofstream(logFile) << "start build_sites=ok\n";
  CHECK(WaitForClient(process->Pid(), dll, 100ms) == ClientAnswer::NoAnswer);

  // Stands in for the event a running client creates.
  HANDLE ready = CreateEventW(nullptr, TRUE, TRUE, (L"Local\\RemudaReady-" + pid).c_str());
  CHECK(WaitForClient(process->Pid(), dll, 5s) == ClientAnswer::Started);
  std::ofstream(logFile) << "refused hooks=failed\n";
  CHECK(WaitForClient(process->Pid(), dll, 5s) == ClientAnswer::Failed);
  // Its hooks are out, so saying it is loaded would be wrong.
  std::ofstream(logFile) << "start build_sites=ok\nstop removed=1\n";
  CHECK(WaitForClient(process->Pid(), dll, 5s) == ClientAnswer::Failed);
  CloseHandle(ready);
}

TEST_CASE("the launcher tells every answer of the client apart") {
  GameFolder game(L"RemudaAnswers");
  const auto dll = game.folder.Path() / "remuda_client.dll";
  std::filesystem::copy(BinFolder() / "fake_client.dll", dll);
  auto process = game.Start();
  Launch launch(game);
  launch.options.clientDll = dll;
  std::string answer;
  ExitCode expected = kLoaded;
  std::string message;
  SUBCASE("started") {
    answer = "start build_sites=ok\ntick t=10\n";
    message = "Remuda is loaded.";
  }
  SUBCASE("could not hook") {
    answer = "refused hooks=MH_ERROR_MEMORY_PROTECT removed=1\n";
    expected = kFailed;
    message = "Remuda could not load. See the log.";
  }
  SUBCASE("hooks were changed") {
    answer = "start build_sites=ok\nHOOK_CHANGED t=10 removed=1\n";
    expected = kHooksChanged;
    message = "Something in the game changed Remuda's hooks, so Remuda stopped.";
  }
  SUBCASE("no log") {
    answer = "no log";
    expected = kNoLog;
    message = "Remuda could not write its log, and it does not run without one.";
  }
  SUBCASE("the game closes while the client is loading") {
    answer = "end while loading";
    expected = kClosedWhileLoading;
    message = "This may be a reaction to Remuda. Do not try again";
  }
  SUBCASE("the game closes just after") {
    answer = "end after loading";
    expected = kClosedWhileLoading;
    message = "This may be a reaction to Remuda. Do not try again";
  }
  std::ofstream(game.folder.Path() / "answer.txt", std::ios::binary) << answer;
  CHECK(RunLauncher(launch.options) == expected);
  CHECK_MESSAGE(launch.Said(message), launch.output);
  // The program keeps the library open, so end it before its folder is deleted.
  process.reset();
}
