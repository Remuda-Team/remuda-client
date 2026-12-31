#include "launcher/launcher.h"

#include <windows.h>

#include <thread>

#include "core/build_id.h"
#include "launcher/game_process.h"

namespace remuda {
namespace {

using Clock = std::chrono::steady_clock;
constexpr auto kWindowTimeout = std::chrono::minutes(5);
constexpr auto kAnswerTimeout = std::chrono::seconds(30);

std::string Utf8(const std::wstring& text) {
  const int size = static_cast<int>(text.size());
  std::string out(static_cast<size_t>(size) * 3, '\0');
  out.resize(WideCharToMultiByte(CP_UTF8, 0, text.data(), size, out.data(),
                                 static_cast<int>(out.size()), nullptr, nullptr));
  return out;
}

bool StillRunning(const LaunchOptions& options, uint32_t pid) {
  for (uint32_t other : FindProcesses(options.gameExe)) {
    if (other == pid) return true;
  }
  return false;
}

ExitCode Finish(const LaunchOptions& options, ExitCode code) {
  switch (code) {
    case kLoaded: options.print("Remuda is loaded."); break;
    case kNotLoaded: options.print("Remuda is not loaded."); break;
    case kWrongVersion:
      options.print("This version of the game isn't supported yet. Remuda did not load.");
      break;
    case kOtherMods: break;  // Printed where the names are known.
    case kTwoGames:
      options.print("More than one copy of the game is running. Close one and start again.");
      break;
    case kGameClosed: options.print("The game closed before Remuda could load."); break;
    case kAccessDenied:
      options.print("Windows refused access to the game. Remuda did not load.");
      break;
    case kFailed: options.print("Remuda could not load. See the log."); break;
    case kClosedWhileLoading:
      options.print(
          "The game closed while Remuda was loading. This may be a reaction to Remuda. Do not try "
          "again before looking at the log.");
      break;
    case kHooksChanged:
      options.print(
          "Something in the game changed Remuda's hooks, so Remuda stopped. Close the game and "
          "look at the log.");
      break;
    case kUnclear:
      options.print("It is not clear whether Remuda loaded. Close the game and look at the log.");
      break;
    case kNoLog:
      options.print("Remuda could not write its log, and it does not run without one.");
      break;
    case kGameDidNotStart: options.print("The game did not start."); break;
  }
  return code;
}

// Loads the client into a game that has passed every check. Never tries a second time: if the
// game closes in response, that is something to look into, not to repeat.
ExitCode Load(const LaunchOptions& options, uint32_t pid) {
  const LoadResult result = LoadClient(pid, options.clientDll);
  switch (result) {
    case LoadResult::Loaded:
    case LoadResult::AlreadyLoaded: break;
    case LoadResult::AccessDenied: return kAccessDenied;
    case LoadResult::ProcessEnded: return kClosedWhileLoading;
    case LoadResult::TimedOut: return kUnclear;
    case LoadResult::Failed: return kFailed;
  }
  switch (WaitForClient(pid, options.clientDll, kAnswerTimeout)) {
    case ClientAnswer::Started: return kLoaded;
    case ClientAnswer::WrongVersion: return kWrongVersion;
    case ClientAnswer::HooksChanged: return kHooksChanged;
    case ClientAnswer::ProcessEnded: return kClosedWhileLoading;
    case ClientAnswer::NoAnswer: return kUnclear;
    // A client that was loaded before from another folder keeps its log there.
    case ClientAnswer::NoLog: return result == LoadResult::AlreadyLoaded ? kUnclear : kNoLog;
    case ClientAnswer::Failed: break;
  }
  return kFailed;
}

ExitCode Run(const LaunchOptions& options) {
  if (options.startGame && FindProcesses(options.gameExe).empty()) options.startGame();
  options.print("Waiting for the game...");

  auto giveUp = Clock::now() + options.startTimeout;
  bool closedOnce = false;
  for (;;) {
    const auto pids = FindProcesses(options.gameExe);
    if (pids.empty()) {
      if (Clock::now() >= giveUp) return closedOnce ? kGameClosed : kGameDidNotStart;
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      continue;
    }
    if (pids.size() > 1) return kTwoGames;

    const uint32_t pid = pids.front();
    const auto program = ProgramPath(pid);
    if (program) {
      const auto sha256 = Sha256File(*program);
      if (!sha256) return kFailed;
      if (!options.isSupported(*sha256)) return kWrongVersion;

      std::string names;
      for (const auto& mod : OtherMods(program->parent_path())) {
        names += (names.empty() ? "" : ", ") + Utf8(mod);
      }
      if (!names.empty()) {
        options.print("Other mods are in the game folder: " + names +
                      ". Move them out and start again.");
        return kOtherMods;
      }
      if (const auto window = WaitForMainWindow(pid, kWindowTimeout, options.windowSteady)) {
        options.print("The game's window is open: " + Utf8(*window));
        return Load(options, pid);
      }
      if (StillRunning(options, pid)) return kFailed;
    } else if (StillRunning(options, pid)) {
      return kAccessDenied;
    }

    // It closed before showing a window. A game launcher may be about to start it again.
    options.print("The game closed. Waiting in case it starts again...");
    closedOnce = true;
    giveUp = Clock::now() + options.restartGrace;
  }
}

// Asks the client in every running copy of the game.
ExitCode Ask(const LaunchOptions& options, bool (*ask)(uint32_t pid), const char* done) {
  bool asked = false;
  for (uint32_t pid : FindProcesses(options.gameExe)) asked |= ask(pid);
  if (!asked) return Finish(options, kNotLoaded);
  options.print(done);
  return kLoaded;
}

}  // namespace

ExitCode RunLauncher(const LaunchOptions& options) { return Finish(options, Run(options)); }

ExitCode RunStop(const LaunchOptions& options) {
  return Ask(options, StopClient, "Asked Remuda to take its hooks out. The log says when it has.\n"
             "If you had turned multiplayer on, restart the game before you play on.");
}

ExitCode RunHost(const LaunchOptions& options) {
  return Ask(options, AskToHost, "Asked Remuda to host a session. The log says how it goes.");
}

}  // namespace remuda
