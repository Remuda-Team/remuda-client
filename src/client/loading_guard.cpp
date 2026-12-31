#include "client/loading_guard.h"

#include "client/game_memory.h"

namespace remuda {

bool LoadingGuard::Loading() const {
  int state = 0;
  return image_.size() >= kGameState + sizeof(state) &&
         SafeRead(reinterpret_cast<uint64_t>(image_.data()) + kGameState, state) &&
         state == kGameLoading;
}

uint8_t* LoadingGuard::Mark() const {
  uint64_t multiplayer = 0;
  if (!ReadImagePointer(image_, kMultiplayerPointer, multiplayer) || multiplayer == 0) {
    return nullptr;
  }
  return reinterpret_cast<uint8_t*>(multiplayer + kMultiplayerStarted);
}

void LoadingGuard::Restore() {
  uint8_t* const mark = hidden_.exchange(nullptr);
  // The game may have dropped that system since, and its memory may be something else by now.
  if (mark && mark == Mark()) *mark = 1;
}

bool LoadingGuard::Busy() const { return hidden_ != nullptr && Loading(); }

void LoadingGuard::AfterUpdate() {
  uint8_t* const mark = Mark();
  uint8_t started = 0;
  if (!mark || !Loading() || !SafeRead(reinterpret_cast<uint64_t>(mark), started) ||
      started == 0) {
    return;
  }
  *mark = 0;
  hidden_ = mark;
}

}  // namespace remuda
