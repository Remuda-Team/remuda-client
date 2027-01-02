#pragma once

#include <atomic>
#include <cstdint>

#include "session/game_memory.h"

namespace remuda {

// Prevents a crash when the world loads while multiplayer is on, for example after a death.
// The code that loads the world then damages memory. So during a load, only the network update sees the multiplayer mark.
class LoadingGuard {
 public:
  LoadingGuard(const std::uint8_t* image, const SessionData& data) : image_(image), data_(data) {}
  // Before and after the network update of the game, in each frame, on the thread of the game.
  void BeforeUpdate() { Restore(); }
  void AfterUpdate();
  void Restore();
  // True while the mark is hidden and the game still loads. Restore must wait then.
  bool Busy() const { return hidden_ != nullptr && Loading(); }

 private:
  bool Loading() const;
  std::uint8_t* Mark() const;

  const std::uint8_t* image_;
  SessionData data_;
  std::atomic<std::uint8_t*> hidden_{nullptr};
};

}  // namespace remuda
