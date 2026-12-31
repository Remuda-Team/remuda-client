#include "client/session_bridge.h"

#include <windows.h>

namespace remuda {
namespace {

// Types of request.
constexpr int kHost = 0;
constexpr int kJoin = 5;

// Offsets in a request. A status is a state followed by a code.
constexpr size_t kType = 0x8;
constexpr size_t kOverallStatus = 0x18;  // a pointer to one
constexpr size_t kPlatformStatus = 0x28;
// Offset in the inner session.
constexpr size_t kCurrentRequest = 0x6f0;

// States of a status.
constexpr LONG kWaiting = 1;
constexpr LONG kFailed = 2;
constexpr LONG kSucceeded = 3;

constexpr int kNetworkMode = 2;
constexpr int kOfflineMode = 0;

void SetStatus(uint8_t* status, LONG state, LONG code) {
  auto* values = reinterpret_cast<volatile LONG*>(status);
  values[1] = code;
  InterlockedExchange(&values[0], state);
}

// The session may be gone by now, so this must not crash.
bool IsCurrentRequest(const uint8_t* inner, const uint8_t* request) {
  const uint8_t* current = nullptr;
  SIZE_T read = 0;
  return ReadProcessMemory(GetCurrentProcess(), inner + kCurrentRequest, &current, sizeof(current),
                           &read) &&
         current == request;
}

}  // namespace

void SessionBridge::Arm() {
  std::lock_guard lock(mutex_);
  stage_ = Stage::Armed;
}

void SessionBridge::Disarm() {
  std::lock_guard lock(mutex_);
  stage_ = Stage::Idle;
  session_ = nullptr;
}

SessionBridge::Stage SessionBridge::CurrentStage() const {
  std::lock_guard lock(mutex_);
  return stage_;
}

void* SessionBridge::Session() const {
  std::lock_guard lock(mutex_);
  return session_;
}

uint64_t SessionBridge::OnDoCmd(void* innerSession, void* request, DoCmdFn original) {
  auto* inner = static_cast<uint8_t*>(innerSession);
  auto* bytes = static_cast<uint8_t*>(request);
  const int type = *reinterpret_cast<const int*>(bytes + kType);
  {
    std::lock_guard lock(mutex_);
    const bool host = stage_ == Stage::Armed && type == kHost;
    const bool join = stage_ == Stage::Hosted && type == kJoin && inner == inner_;
    if (host || join) {
      // From here to the return: what the game does with a request it accepts.
      auto* overall = *reinterpret_cast<uint8_t**>(bytes + kOverallStatus);
      SetStatus(overall, kWaiting, 0);
      SetStatus(bytes + kPlatformStatus, kWaiting, 0);
      *reinterpret_cast<uint8_t**>(inner + kCurrentRequest) = bytes;
      inner_ = inner;
      request_ = bytes;
      deadline_ = 0;
      stage_ = host ? Stage::Hosting : Stage::Joining;
      if (host) relay_.RequestHost();
      return 1;
    }
  }
  return original(innerSession, request);
}

uint64_t SessionBridge::OnSessionHost(void* session, void* player, int mode, int publicSlots,
                                      int privateSlots, void* attributes, uint32_t flags,
                                      void* data, uint32_t size, void* status,
                                      SessionHostFn original) {
  bool changed = false;
  {
    std::lock_guard lock(mutex_);
    changed = stage_ == Stage::Armed && mode == kNetworkMode;
  }
  const uint64_t result = original(session, player, changed ? kOfflineMode : mode, publicSlots,
                                   privateSlots, attributes, flags, data, size, status);
  if (!changed) return result;
  if (static_cast<uint8_t>(result) == 0) {
    Disarm();
  } else {
    std::lock_guard lock(mutex_);
    session_ = session;
  }
  return result;
}

void SessionBridge::OnFrame(uint64_t nowMs) {
  std::lock_guard lock(mutex_);
  if (stage_ == Stage::Joining) {
    // The only player who joins this way is the host, and the server already agreed to that.
    Finish(true);
  } else if (stage_ == Stage::Hosting) {
    if (deadline_ == 0) deadline_ = nowMs + kTimeoutMs;
    if (const auto answer = relay_.TakeHostAnswer()) {
      Finish(*answer);
    } else if (nowMs >= deadline_) {
      Finish(false);
    }
  }
}

void SessionBridge::Finish(bool success) {
  const bool present = IsCurrentRequest(inner_, request_);
  if (present) {
    SetStatus(request_ + kPlatformStatus, success ? kSucceeded : kFailed, success ? 0 : -1);
  }
  const bool succeeded = present && success;
  if (!succeeded) session_ = nullptr;
  stage_ = succeeded && stage_ == Stage::Hosting ? Stage::Hosted : Stage::Idle;
}

}  // namespace remuda
