#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

#include "engine/hook_sites.h"

namespace remuda {

struct ModuleConfig {
  std::uint8_t* image = nullptr;  // start of the game in memory
  std::size_t image_size = 0;
  std::span<const HookSite> sites;  // in the order of SiteIndex
  bool supported_build = false;
  std::uint32_t process_id = 0;  // for the names of the events
  std::filesystem::path log;
  std::chrono::milliseconds tick{10'000};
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
// The log of a module, next to the DLL: logs\game-<pid>.log
std::filesystem::path LogPath(const std::filesystem::path& dll, std::uint32_t process_id);

// Installs the save guard and the counters. Returns after the stop event, or if it refuses to start.
// It sets the ready event when the start ends, with each result.
ModuleResult RunModule(const ModuleConfig& config);

}  // namespace remuda
