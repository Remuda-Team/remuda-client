#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace remuda {

enum ExitCode {
  kLoaded = 0,
  kNotLoaded = 1,
  kWrongVersion = 2,
  kOtherMods = 3,
  kTwoGames = 4,
  kGameClosed = 5,
  kAccessDenied = 6,
  kFailed = 7,
  kGameDidNotStart = 8,
  kClosedWhileLoading = 9,
  kHooksChanged = 10,
  kUnclear = 11,
  kNoLog = 12,
};

struct LaunchOptions {
  std::wstring gameExe = L"RDR.exe";
  std::filesystem::path clientDll;
  std::function<bool(std::string_view sha256)> isSupported;
  // Starts the game. Left empty when the user starts it another way.
  std::function<void()> startGame;
  std::function<void(const std::string&)> print;
  std::chrono::milliseconds startTimeout = std::chrono::minutes(5);
  // How long to wait for the game to come back if it closes before showing a window.
  std::chrono::milliseconds restartGrace = std::chrono::seconds(60);
  // How long the game's window must have been open before the client is loaded.
  std::chrono::milliseconds windowSteady = std::chrono::seconds(5);
};

// Waits for the game, checks it, and loads the client into it.
ExitCode RunLauncher(const LaunchOptions& options);

// Asks the client in the running game to take its hooks out.
ExitCode RunStop(const LaunchOptions& options);

// Asks the client in the running game to host a session.
ExitCode RunHost(const LaunchOptions& options);

}  // namespace remuda
