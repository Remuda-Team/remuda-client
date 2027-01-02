#include "session/loading_guard.h"

namespace remuda {
namespace {
constexpr std::int32_t kLoading = 5;
}

bool LoadingGuard::Loading() const {
  std::int32_t state = 0;
  return SafeRead(image_ + data_.state, state) && state == kLoading;
}

std::uint8_t* LoadingGuard::Mark() const {
  std::uint8_t* manager = ReadPointer(image_ + data_.multiplayer);
  return manager ? manager + kMultiplayerMark : nullptr;
}

void LoadingGuard::Restore() {
  std::uint8_t* mark = hidden_.exchange(nullptr);
  // If the game replaced its manager, the old memory can belong to something else now.
  if (mark && mark == Mark()) *mark = 1;
}

void LoadingGuard::AfterUpdate() {
  if (!Loading()) return;
  std::uint8_t* mark = Mark();
  std::uint8_t value = 0;
  if (!mark || !SafeRead(mark, value) || value == 0) return;
  *mark = 0;
  hidden_ = mark;
}

}  // namespace remuda
