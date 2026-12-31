#include "client/loading_guard.h"

#include "client/game_memory.h"

namespace remuda {

void LoadingGuard::Restore() {
  if (uint8_t* const mark = hidden_.exchange(nullptr)) *mark = 1;
}

void LoadingGuard::AfterUpdate(std::span<const uint8_t> image) {
  int state = 0;
  uint64_t multiplayer = 0;
  uint8_t started = 0;
  if (image.size() < kGameState + sizeof(state) ||
      !SafeRead(reinterpret_cast<uint64_t>(image.data()) + kGameState, state) ||
      state != kGameLoading || !ReadImagePointer(image, kMultiplayerPointer, multiplayer) ||
      multiplayer == 0 || !SafeRead(multiplayer + kMultiplayerStarted, started) || started == 0) {
    return;
  }
  auto* const mark = reinterpret_cast<uint8_t*>(multiplayer + kMultiplayerStarted);
  *mark = 0;
  hidden_ = mark;
}

}  // namespace remuda
