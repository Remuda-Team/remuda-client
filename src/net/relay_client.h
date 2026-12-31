#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "net/bounded_queue.h"
#include "net/udp_socket.h"
#include "net/wire.h"

namespace remuda {

struct Received {
  uint16_t sender;
  std::vector<uint8_t> payload;
};

// The client's side of the relay. It has its own thread, and no function here waits for the
// network, except Stop. Once a connection is lost it stays lost: the game would still be using
// the old player ID.
class RelayClient {
 public:
  struct Timing {
    std::chrono::milliseconds retry{500};     // between repeated requests
    std::chrono::milliseconds ping{2'000};
    std::chrono::milliseconds silence{6'000};  // three pings without an answer
  };
  static constexpr size_t kQueueLimit = 4096;

  RelayClient() = default;
  // `log` is called on the network thread when a connection is made or lost.
  explicit RelayClient(Timing timing, std::function<void(const std::string&)> log = {})
      : timing_(timing), log_(std::move(log)) {}
  RelayClient(const RelayClient&) = delete;
  RelayClient& operator=(const RelayClient&) = delete;
  ~RelayClient();

  // Connects to a relay on this computer, and keeps trying until there is one. Call it once.
  void Start(uint16_t port);
  void Stop();

  bool Connected() const { return id_ != 0; }
  uint16_t Id() const { return id_; }  // 0 when not connected

  // False if there is no connection or the packet is too long.
  bool SendGame(uint16_t target, std::span<const uint8_t> packet);
  std::vector<Received> TakeReceived();

  void RequestHost();
  // The answer to the last request, once.
  std::optional<bool> TakeHostAnswer();

 private:
  enum class Answer { None, Waiting, Yes, No };

  void Run(uint16_t port);
  // False if this message ends the connection.
  bool OnMessage(Message message);
  void Say(const std::string& line) const { if (log_) log_(line); }

  Timing timing_;
  std::function<void(const std::string&)> log_;
  std::thread thread_;
  std::atomic<bool> stop_ = false;
  std::atomic<uint16_t> id_ = 0;
  std::atomic<Answer> answer_ = Answer::None;
  uint64_t token_ = 0;  // network thread only
  BoundedQueue<Message, kQueueLimit> outgoing_;
  BoundedQueue<Received, kQueueLimit> received_;
};

}  // namespace remuda
