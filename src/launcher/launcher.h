#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

#include "engine/build_id.h"
#include "launcher/server_query.h"
#include "module/start_options.h"

namespace remuda {

std::vector<std::uint32_t> FindProcesses(std::wstring_view exe_name);

enum class WindowResult { Visible, ProcessEnded, TimedOut };
WindowResult WaitForVisibleWindow(std::uint32_t process_id, std::chrono::milliseconds timeout);

// The names of mod files in the game folder: dinput8.dll and each .asi file.
std::vector<std::wstring> OtherMods(const std::filesystem::path& game_folder);

enum class LoadResult { Loaded, AlreadyLoaded, AccessDenied, ProcessEnded, TimedOut, Failed };
LoadResult LoadModule(std::uint32_t process_id, const std::filesystem::path& dll);

enum ExitCode : int {
  kLoaded = 0,
  kUsage = 1,
  kUnsupportedBuild = 2,
  kOtherMods = 3,
  kTwoCopies = 4,
  kGameClosed = 5,
  kAccessDenied = 6,
  kNotLoaded = 7,
  kGameNotStarted = 8,
  kNothingToStop = 9,
  kStartFailed = 10,
  kNoServer = 11,
};

// The steps that the player sees on the loading screen.
enum class LaunchStage { Server, Game, Module, Intro, World, Session, InWorld };
const char* Name(LaunchStage stage);

struct LauncherOptions {
  std::wstring exe_name = L"RDR.exe";
  std::filesystem::path dll;
  std::function<bool()> start_game;  // empty: only wait for the game
  StartOptions start;                // what the module does in the game
  std::string server;                // not empty: ask this server first, and then join it
  std::function<void(const ServerAnswer&)> on_server;
  // Set: Launch calls it for each new stage, and returns only when the player is in the world or the start failed.
  std::function<void(LaunchStage)> on_stage;
  std::function<bool(std::string_view)> is_supported = IsSupportedBuild;
  std::chrono::milliseconds game_timeout = std::chrono::minutes(5);
  std::chrono::milliseconds window_timeout = std::chrono::minutes(5);
  std::chrono::milliseconds ready_timeout = std::chrono::seconds(30);
  std::chrono::milliseconds world_timeout = std::chrono::minutes(3);
};

// Starts or finds the game, checks it and loads the module. Writes one message for the player.
ExitCode Launch(const LauncherOptions& options, std::ostream& out);

// Asks the module in the running game to stop.
ExitCode StopModule(const LauncherOptions& options, std::ostream& out);

}  // namespace remuda
