#pragma once

#include <windows.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

#include "client/hook_sites.h"

namespace remuda {

struct Tick {
  long long seconds = 0;
  uint64_t preUpdate = 0;
  uint64_t sendPacket = 0;
  uint64_t unpack = 0;
  bool intact = false;
};
std::string FormatTick(const Tick& tick);

// What the game's network code looks like right now. -1 means it could not be read.
struct Probe {
  int manager = -1;
  int netState = -1;
  int allocator = -1;
  int players = -1;
  int playerIndex = -1;
};
std::string FormatProbe(const Probe& probe);

// Only reads. Any address that is not readable gives -1.
Probe ReadProbe(std::span<const uint8_t> image);

struct ClientConfig {
  std::span<const uint8_t> image;
  // Must be in the order pre_update, send_packet, unpack.
  std::span<const HookSite> sites;
  std::filesystem::path logFile;
  HANDLE ready = nullptr;
  HANDLE stop = nullptr;
  std::chrono::milliseconds tickEvery{10'000};
  std::chrono::milliseconds settle{1'000};
};

// Checks the sites, hooks them, and logs until `stop` is set. Changes nothing the game does.
void RunClient(const ClientConfig& config);

}  // namespace remuda
