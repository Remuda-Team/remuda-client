#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

#include "session/game_memory.h"

namespace remuda {

enum class SessionBlock { None, NoNetwork, NetworkNotReady, NoMemory, NoPlayer, NoFreePlace, NoMultiplayer };
const char* Name(SessionBlock block);

// Only reads. A value that is not readable counts as missing.
SessionBlock CheckSession(const std::uint8_t* image, const SessionData& data);
void* LocalPlayer(const std::uint8_t* image, const SessionData& data);  // null without a valid identity

// Starts the multiplayer part of the game, and then hosts one session. It makes one attempt.
class SessionStart {
 public:
  using Duration = std::chrono::milliseconds;
  static constexpr Duration kLimit{30'000};  // for the game to become ready
  struct Calls {
    std::function<void(void* manager)> start_multiplayer;
    std::function<bool(void* player)> host;
  };
  enum class Step { Waiting, Asked, Failed };

  SessionStart(const std::uint8_t* image, const SessionData& data, Calls calls, std::function<void(std::string_view)> report)
      : image_(image), data_(data), calls_(std::move(calls)), report_(std::move(report)) {}
  // In each frame after the world shows, on the thread of the game.
  Step OnFrame(Duration now);
  Step Current() const { return step_; }

 private:
  const std::uint8_t* image_;
  SessionData data_;
  Calls calls_;
  std::function<void(std::string_view)> report_;
  Step step_ = Step::Waiting;
  bool begun_ = false, multiplayer_asked_ = false;
  Duration begin_{0};
};

}  // namespace remuda
