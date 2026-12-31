#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>

#include "net/relay_client.h"

namespace remuda {

// Answers two requests the PC game has code for but always refuses: "host a session" and "join
// the session I host". The Remuda server decides instead. It does so for one hosting attempt
// after Arm, and only for the session of that attempt. Every other request goes to the game's
// own function.
class SessionBridge {
 public:
  using DoCmdFn = uint64_t (*)(void* innerSession, void* request);
  using SessionHostFn = uint64_t (*)(void* session, void* player, int mode, int publicSlots,
                                     int privateSlots, void* attributes, uint32_t flags,
                                     void* data, uint32_t size, void* status);
  static constexpr uint64_t kTimeoutMs = 5'000;

  // `log` gets a line for every step of an attempt.
  explicit SessionBridge(RelayClient& relay, std::function<void(const std::string&)> log = {})
      : relay_(relay), log_(std::move(log)) {}

  void Arm();
  void Disarm();
  // Ends any attempt and allows no new one. A request the game is waiting for can only be answered
  // on the next frame: until then CurrentStage() is not Idle.
  void BeginStop();

  // Idle again after a successful attempt too: then there is nothing left to answer.
  enum class Stage { Idle, Armed, Hosting, Hosted, Joining };
  Stage CurrentStage() const;
  // The session of the last attempt, unless it failed.
  void* Session() const;

  uint64_t OnDoCmd(void* innerSession, void* request, DoCmdFn original);
  uint64_t OnSessionHost(void* session, void* player, int mode, int publicSlots,
                         int privateSlots, void* attributes, uint32_t flags, void* data,
                         uint32_t size, void* status, SessionHostFn original);
  // Once per frame on the game's thread. Finishes a request that has its answer, and gives
  // up on a stage that takes longer than kTimeoutMs.
  void OnFrame(uint64_t nowMs);

 private:
  // Tells the game how its request ended, unless the game has dropped it.
  void Finish(std::string_view result);
  void Enter(Stage stage);
  void Say(const std::string& line) const;

  RelayClient& relay_;
  std::function<void(const std::string&)> log_;
  bool stopping_ = false;
  mutable std::mutex mutex_;
  Stage stage_ = Stage::Idle;
  void* session_ = nullptr;
  uint8_t* inner_ = nullptr;
  uint8_t* request_ = nullptr;
  uint64_t deadline_ = 0;  // for the current stage; 0 until its first frame
};

const char* Name(SessionBridge::Stage stage);

}  // namespace remuda
