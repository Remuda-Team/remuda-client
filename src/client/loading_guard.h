#pragma once

#include <atomic>
#include <cstdint>
#include <span>

namespace remuda {

// Keeps the game from crashing when it loads the world again with multiplayer on, as it does after
// a death in single player. The game's own multiplayer never does that: there a player comes back
// without a new load. The code that builds the world then takes its multiplayer paths, and damages
// memory. So while the game is loading, only the network update sees that multiplayer is on.
class LoadingGuard {
 public:
  // Around the game's network update, every frame, on the game's thread. The first one always puts
  // back what the second one changed.
  void BeforeUpdate() { Restore(); }
  void AfterUpdate(std::span<const uint8_t> image);
  // Puts the mark back, if it is cleared. Also for when the hooks are out.
  void Restore();

 private:
  std::atomic<uint8_t*> hidden_ = nullptr;  // the mark we cleared
};

}  // namespace remuda
