#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string_view>

namespace remuda {

// The game has the code to host and to join a session, but on a PC it always refuses these two requests.
// Remuda answers them, and only for the session that Remuda starts. All other requests go to the game.
class SessionBridge {
 public:
  using Duration = std::chrono::milliseconds;
  using DoCmd = std::uint64_t (*)(void* inner, void* request);
  using Host = std::uint64_t (*)(void* session, void* player, int mode, int public_slots, int private_slots, const void* attributes,
                                 std::uint32_t flags, void* data, std::uint32_t size, void* status);
  using Report = std::function<void(std::string_view)>;
  // The decision of the Remuda Server about "can I host?". Empty while there is no answer yet.
  using Decision = std::function<std::optional<bool>()>;
  static constexpr Duration kLimit{5'000};  // for each stage

  SessionBridge(Decision decision, Report report) : decision_(std::move(decision)), report_(std::move(report)) {}

  enum class Stage { Idle, Armed, Hosting, Hosted, Joining };
  void Arm();
  void Disarm();
  // No new attempt after this. A request that waits gets its answer in the next frame.
  void BeginStop();
  Stage Current() const;
  void* Session() const;  // the session of the last attempt, or null if it failed

  std::uint64_t OnDoCmd(void* inner, void* request, DoCmd original);
  std::uint64_t OnHost(void* session, void* player, int mode, int public_slots, int private_slots, const void* attributes,
                       std::uint32_t flags, void* data, std::uint32_t size, void* status, Host original);
  // One time in each frame, on the thread of the game.
  void OnFrame(Duration now);

 private:
  void Enter(Stage stage);
  void Finish(std::string_view result);

  Decision decision_;
  Report report_;
  mutable std::mutex mutex_;
  Stage stage_ = Stage::Idle;
  std::optional<Duration> entered_;
  bool stopping_ = false;
  void* session_ = nullptr;
  std::uint8_t* inner_ = nullptr;
  std::uint8_t* request_ = nullptr;
};

const char* Name(SessionBridge::Stage stage);

}  // namespace remuda
