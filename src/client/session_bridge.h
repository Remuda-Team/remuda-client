#pragma once

#include <cstdint>
#include <mutex>

#include "net/relay_client.h"

namespace remuda {

// Answers two requests the PC game has code for but always refuses: "host a session" and "join
// the session I host". The Remuda server decides instead. It does so for one hosting attempt
// after Arm; every other request, at any other time, goes to the game's own function.
class SessionBridge {
 public:
  using DoCmdFn = uint64_t (*)(void* innerSession, void* request);
  using SessionHostFn = uint64_t (*)(void* session, void* player, int mode, int publicSlots,
                                     int privateSlots, void* attributes, uint32_t flags,
                                     void* data, uint32_t size, void* status);
  static constexpr uint64_t kTimeoutMs = 5'000;

  explicit SessionBridge(RelayClient& relay) : relay_(relay) {}

  void Arm();
  void Disarm();

  // Idle again after a successful attempt too: then there is nothing left to answer.
  enum class Stage { Idle, Armed, Hosting, Hosted, Joining };
  Stage CurrentStage() const;
  // The session of the last attempt, unless it failed.
  void* Session() const;

  uint64_t OnDoCmd(void* innerSession, void* request, DoCmdFn original);
  uint64_t OnSessionHost(void* session, void* player, int mode, int publicSlots,
                         int privateSlots, void* attributes, uint32_t flags, void* data,
                         uint32_t size, void* status, SessionHostFn original);
  // Once per frame on the game's thread. Finishes a request that has its answer.
  void OnFrame(uint64_t nowMs);

 private:
  // Tells the game how its request ended, if the game still has it.
  void Finish(bool success);

  RelayClient& relay_;
  mutable std::mutex mutex_;
  Stage stage_ = Stage::Idle;
  void* session_ = nullptr;
  uint8_t* inner_ = nullptr;
  uint8_t* request_ = nullptr;
  uint64_t deadline_ = 0;  // 0 until the first frame after the request
};

}  // namespace remuda
