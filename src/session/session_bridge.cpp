#include "session/session_bridge.h"

#include <windows.h>

#include <cstring>
#include <format>

#include "session/game_memory.h"

namespace remuda {
namespace {
constexpr int kHostRequest = 0, kJoinRequest = 5;
// Offsets in a request. A status is a state and then a code.
constexpr std::size_t kType = 0x8, kCallerStatus = 0x18, kPlatformStatus = 0x28;
constexpr LONG kWaiting = 1, kFailed = 2, kSucceeded = 3;
constexpr int kNetworkMode = 2, kOfflineMode = 0;

void SetStatus(std::uint8_t* status, LONG state, LONG code) {
  auto* values = reinterpret_cast<volatile LONG*>(status);
  values[1] = code;
  InterlockedExchange(&values[0], state);  // last, because another thread can wait for it
}
}  // namespace

const char* Name(SessionBridge::Stage stage) {
  switch (stage) {
    case SessionBridge::Stage::Idle: return "idle";
    case SessionBridge::Stage::Armed: return "armed";
    case SessionBridge::Stage::Hosting: return "hosting";
    case SessionBridge::Stage::Hosted: return "hosted";
    case SessionBridge::Stage::Joining: return "joining";
  }
  return "unknown";
}

void SessionBridge::Enter(Stage stage) {
  stage_ = stage;
  entered_.reset();
}
void SessionBridge::Arm() {
  std::lock_guard lock(mutex_);
  if (!stopping_) Enter(Stage::Armed);
}
void SessionBridge::Disarm() {
  std::lock_guard lock(mutex_);
  Enter(Stage::Idle);
  session_ = nullptr;
}
void SessionBridge::BeginStop() {
  std::lock_guard lock(mutex_);
  stopping_ = true;
  if (stage_ != Stage::Hosting && stage_ != Stage::Joining) Enter(Stage::Idle);
}
SessionBridge::Stage SessionBridge::Current() const {
  std::lock_guard lock(mutex_);
  return stage_;
}
void* SessionBridge::Session() const {
  std::lock_guard lock(mutex_);
  return session_;
}

std::uint64_t SessionBridge::OnDoCmd(void* inner, void* request, DoCmd original) {
  auto* bytes = static_cast<std::uint8_t*>(request);
  int type = 0;
  std::memcpy(&type, bytes + kType, sizeof type);
  {
    std::lock_guard lock(mutex_);
    const bool ours = session_ && inner == static_cast<std::uint8_t*>(session_) + kSessionInner;
    const bool host = stage_ == Stage::Armed && type == kHostRequest;
    const bool join = stage_ == Stage::Hosted && type == kJoinRequest;
    if (ours && !stopping_ && (host || join)) {
      // The same writes as the game makes when it accepts a request.
      std::uint8_t* caller = nullptr;
      std::memcpy(&caller, bytes + kCallerStatus, sizeof caller);
      SetStatus(caller, kWaiting, 0);
      SetStatus(bytes + kPlatformStatus, kWaiting, 0);
      inner_ = static_cast<std::uint8_t*>(inner);
      request_ = bytes;
      std::memcpy(inner_ + kInnerRequest, &request_, sizeof request_);
      Enter(host ? Stage::Hosting : Stage::Joining);
      report_(host ? "session request=host waiting" : "session request=join waiting");
      return 1;
    }
  }
  return original(inner, request);
}

std::uint64_t SessionBridge::OnHost(void* session, void* player, int mode, int public_slots, int private_slots, const void* attributes,
                                    std::uint32_t flags, void* data, std::uint32_t size, void* status, Host original) {
  bool ours = false;
  {
    std::lock_guard lock(mutex_);
    ours = stage_ == Stage::Armed && mode == kNetworkMode;
    // Set before the call, because the game can send its first request during it.
    if (ours) session_ = session;
  }
  const std::uint64_t result =
      original(session, player, ours ? kOfflineMode : mode, public_slots, private_slots, attributes, flags, data, size, status);
  if (!ours) return result;
  const bool started = static_cast<std::uint8_t>(result) != 0;
  report_(started ? "session host started=1" : "session host started=0");
  if (!started) Disarm();
  return result;
}

void SessionBridge::OnFrame(Duration now) {
  std::lock_guard lock(mutex_);
  if (stage_ == Stage::Idle) return;
  if (!entered_) entered_ = now;
  const bool late = now - *entered_ >= kLimit;
  if (stage_ == Stage::Hosting || stage_ == Stage::Joining) {
    // The session can be gone. Then the memory of the request can belong to something else.
    if (ReadPointer(inner_ + kInnerRequest) != request_) return Finish("dropped");
    if (stopping_) return Finish("stopped");
    // Only the host joins in this way, and the server already agreed to the host.
    if (stage_ == Stage::Joining) return Finish("yes");
    if (const auto answer = decision_()) return Finish(*answer ? "yes" : "no");
    if (late) Finish("timeout");
  } else if (late) {
    report_(std::format("session expired stage={}", Name(stage_)));
    if (stage_ == Stage::Armed) session_ = nullptr;
    Enter(Stage::Idle);
  }
}

void SessionBridge::Finish(std::string_view result) {
  const bool success = result == "yes", host = stage_ == Stage::Hosting;
  if (result != "dropped") SetStatus(request_ + kPlatformStatus, success ? kSucceeded : kFailed, success ? 0 : -1);
  report_(std::format("session request={} result={}", host ? "host" : "join", result));
  if (!success) session_ = nullptr;
  Enter(host && success ? Stage::Hosted : Stage::Idle);
}

}  // namespace remuda
