#include "client/session_bridge.h"

#include <windows.h>

#include <format>

#include "client/game_memory.h"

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

void SessionBridge::Arm() {
  std::lock_guard lock(mutex_);
  if (!stopping_) Enter(Stage::Armed);
}

void SessionBridge::BeginStop() {
  std::lock_guard lock(mutex_);
  stopping_ = true;
  if (stage_ != Stage::Hosting && stage_ != Stage::Joining) Enter(Stage::Idle);
}

void SessionBridge::Disarm() {
  std::lock_guard lock(mutex_);
  Enter(Stage::Idle);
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
    const bool ours = session_ && inner == static_cast<uint8_t*>(session_) + kSessionInner;
    const bool host = ours && stage_ == Stage::Armed && type == kHost;
    const bool join = ours && stage_ == Stage::Hosted && type == kJoin;
    if (!stopping_ && (host || join)) {
      // From here to the return: what the game does with a request it accepts.
      auto* overall = *reinterpret_cast<uint8_t**>(bytes + kOverallStatus);
      SetStatus(overall, kWaiting, 0);
      SetStatus(bytes + kPlatformStatus, kWaiting, 0);
      *reinterpret_cast<uint8_t**>(inner + kCurrentRequest) = bytes;
      inner_ = inner;
      request_ = bytes;
      Enter(host ? Stage::Hosting : Stage::Joining);
      if (host) relay_.RequestHost();
      Say(host ? "request host waiting" : "request join waiting");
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
    // Known before the call, because the game may send its first request during it.
    if (changed) session_ = session;
  }
  const uint64_t result = original(session, player, changed ? kOfflineMode : mode, publicSlots,
                                   privateSlots, attributes, flags, data, size, status);
  if (!changed) return result;
  const bool started = static_cast<uint8_t>(result) != 0;
  Say(std::format("attempt session_host result={}", started ? 1 : 0));
  if (!started) Disarm();
  return result;
}

void SessionBridge::OnFrame(uint64_t nowMs) {
  std::lock_guard lock(mutex_);
  if (stage_ == Stage::Idle) return;
  if (deadline_ == 0) deadline_ = nowMs + kTimeoutMs;
  const bool late = nowMs >= deadline_;
  if (stage_ == Stage::Hosting || stage_ == Stage::Joining) {
    if (!IsCurrentRequest(inner_, request_)) {
      Finish("dropped");
    } else if (stopping_) {
      Finish("stopped");
    } else if (stage_ == Stage::Joining) {
      // The only player who joins this way is the host, and the server already agreed to that.
      Finish("yes");
    } else if (const auto answer = relay_.TakeHostAnswer()) {
      Finish(*answer ? "yes" : "no");
    } else if (late) {
      Finish("timeout");
    }
  } else if (late) {
    // The game did not send the request we were waiting for. Do not answer a later one.
    Say(std::format("attempt expired stage={}", Name(stage_)));
    if (stage_ == Stage::Armed) session_ = nullptr;
    Enter(Stage::Idle);
  }
}

void SessionBridge::Finish(std::string_view result) {
  const bool success = result == "yes";
  if (result != "dropped") {
    SetStatus(request_ + kPlatformStatus, success ? kSucceeded : kFailed, success ? 0 : -1);
  }
  const bool host = stage_ == Stage::Hosting;
  Say(std::format("request {} result={}", host ? "host" : "join", result));
  if (!success) session_ = nullptr;
  Enter(host && success ? Stage::Hosted : Stage::Idle);
}

void SessionBridge::Enter(Stage stage) {
  stage_ = stage;
  deadline_ = 0;
}

void SessionBridge::Say(const std::string& line) const {
  if (log_) log_(line);
}

}  // namespace remuda
