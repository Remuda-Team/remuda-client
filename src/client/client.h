#pragma once

#include <windows.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

#include "client/game_address.h"
#include "client/hook_sites.h"

namespace remuda {

struct Tick {
  long long seconds = 0;
  uint64_t preUpdate = 0;
  uint64_t sendPacket = 0;
  uint64_t unpack = 0;
  uint64_t receive = 0;
  int player = 0;  // our ID on the relay, 0 when not connected
  uint64_t relayedOut = 0;
  uint64_t relayedIn = 0;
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
  int multiplayer = -1;  // whether the game's multiplayer system has been started
  int objects = -1;      // whether the objects it creates exist
};
std::string FormatProbe(const Probe& probe);

// Only reads. Any address that is not readable gives -1.
Probe ReadProbe(std::span<const uint8_t> image);

struct ClientConfig {
  std::span<const uint8_t> image;
  // Must be in the order of SiteIndex.
  std::span<const HookSite> sites;
  std::filesystem::path logFile;
  HANDLE ready = nullptr;
  HANDLE stop = nullptr;
  // Set once for every request to host. Resets itself.
  HANDLE host = nullptr;
  // Set to use the test tool in test_kill.h. Resets itself.
  HANDLE kill = nullptr;
  std::chrono::milliseconds tickEvery{10'000};
  std::chrono::milliseconds settle{1'000};
  // How long stopping waits for the game to finish loading, if it is.
  std::chrono::milliseconds loadEnd{10'000};
  uint16_t relayPort = kGamePort;
};

// Checks the sites, hooks them, connects to the relay, and logs until `stop` is set. The game's
// packets to and from Remuda players go through the relay, and when `host` is set the game is
// asked to host a session. While the game loads with multiplayer on, most of it does not see that
// multiplayer is on (loading_guard.h). Nothing else the game does changes.
void RunClient(const ClientConfig& config);

}  // namespace remuda
