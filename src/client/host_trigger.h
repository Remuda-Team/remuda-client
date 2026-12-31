#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>

#include "client/session_bridge.h"
#include "net/relay_client.h"

namespace remuda {

enum class HostBlock {
  None,
  NoManager,
  NetworkNotRunning,
  NoAllocator,
  NoPlayer,
  SessionBusy,
  NoRelay,
  NoMultiplayer
};

// What the game's own hosting function needs.
struct GameView {
  bool manager = false;
  bool networkRunning = false;
  bool allocator = false;
  void* player = nullptr;  // the first local player
  bool sessionFree = false;
  // The game's own multiplayer system. Single player leaves it off.
  void* multiplayerManager = nullptr;
  bool multiplayerStarted = false;
  bool multiplayerObjects = false;  // created when it starts, and used once a session is ready
};

// Only reads. Anything that cannot be read counts as missing.
GameView ReadGameView(std::span<const uint8_t> image);

HostBlock CheckReady(const GameView& game, bool relayConnected);

// Asks the game to host a session, by calling the game's own function for it. The game needs its
// multiplayer system for that, so the first request starts it and the next one hosts.
class HostTrigger {
 public:
  using HostSessionFn = uint64_t (*)(void* player, const int8_t* slot, const void* attributes,
                                     int totalSlots, int privateSlots, bool lan, bool flag);

  using StartMultiplayerFn = void (*)(void* manager);

  // `log` gets the lines that must be written before the game is called.
  HostTrigger(std::span<const uint8_t> image, HostSessionFn hostSession,
              StartMultiplayerFn startMultiplayer, SessionBridge& bridge, RelayClient& relay,
              std::function<void(const std::string&)> log = {})
      : image_(image),
        hostSession_(hostSession),
        startMultiplayer_(startMultiplayer),
        bridge_(bridge),
        relay_(relay),
        log_(std::move(log)) {}

  // Asks for one attempt. From any thread.
  void Request() { requested_ = true; }
  // Once per frame on the game's thread. Makes the attempt, and returns a line for the log.
  std::optional<std::string> OnFrame();
  // True once the game has been asked.
  bool Asked() const { return asked_; }

 private:
  std::span<const uint8_t> image_;
  HostSessionFn hostSession_;
  StartMultiplayerFn startMultiplayer_;
  SessionBridge& bridge_;
  RelayClient& relay_;
  std::function<void(const std::string&)> log_;
  std::atomic<bool> requested_ = false;
  std::atomic<bool> asked_ = false;
};

}  // namespace remuda
