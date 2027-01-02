#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>

#include "engine/game_link.h"
#include "engine/hook_sites.h"
#include "engine/world_start.h"
#include "module/module_state.h"
#include "session/game_memory.h"
#include "session/session_link.h"

namespace remuda {

struct ModuleConfig {
  std::uint8_t* image = nullptr;  // start of the game in memory
  std::size_t image_size = 0;
  std::span<const HookSite> sites;  // in the order of SiteIndex
  bool supported_build = false;
  std::uint32_t process_id = 0;  // for the names of the events
  std::filesystem::path log;
  std::chrono::milliseconds tick{10'000};        // between two tick lines
  std::chrono::milliseconds guard_check{1'000};  // between two checks of the hooks
  const GameData* world = nullptr;               // set: start directly in the open world
  const SessionData* session = nullptr;          // set: host a session in that world
  bool test_kill = false;                        // for tests: an event kills the player
  std::string server, player_name;               // not empty: join this server before the world starts
};

enum class ModuleResult { Refused, Stopped, HookChanged };

struct TickInfo {
  long long seconds = 0;
  std::uint64_t pre_update = 0, send_packet = 0, unpack = 0, saves = 0;
  bool intact = false;
};
std::string FormatTick(const TickInfo& tick);

std::wstring ReadyEventName(std::uint32_t process_id);
std::wstring StopEventName(std::uint32_t process_id);
// The stage for the loading screen. After the player is in the world, it stays there.
StartStage NextStage(StartStage now, WorldStart::Step world, bool with_session, SessionLink::Progress session);

std::wstring KillEventName(std::uint32_t process_id);  // for tests
// The log of a module, next to the DLL: logs\game-<pid>.log
std::filesystem::path LogPath(const std::filesystem::path& dll, std::uint32_t process_id);

// Installs the save guard and the counters. Returns after the stop event, or if it refuses to start.
// It sets the ready event when the start ends, with each result.
ModuleResult RunModule(const ModuleConfig& config);

// Call it after RunModule. It returns at once if there is no save guard. If there is one, it checks the guard
// until the process ends. If somebody removes the guard, it tells the launcher and calls guard_lost one time.
void WatchSaveGuard(const ModuleConfig& config, const std::function<void()>& guard_lost);

}  // namespace remuda
