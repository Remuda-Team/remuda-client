#pragma once

#include <doctest/doctest.h>

#include <atomic>
#include <optional>
#include <thread>

#include "server/run_relay.h"

namespace remuda {

// The real relay, on a free port unless one is given.
class LocalServer {
 public:
  explicit LocalServer(uint16_t port = 0) : socket_(UdpSocket::Open(port)) {
    REQUIRE(socket_);
    thread_ = std::thread([this] { RunRelay(*socket_, relay_, stop_); });
  }
  ~LocalServer() { Stop(); }
  void Stop() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
    socket_.reset();
  }
  uint16_t Port() const { return socket_->Port(); }

 private:
  std::optional<UdpSocket> socket_;
  uint64_t token_ = 500;
  Relay relay_{[this] { return ++token_; }};
  std::atomic<bool> stop_ = false;
  std::thread thread_;
};

}  // namespace remuda
