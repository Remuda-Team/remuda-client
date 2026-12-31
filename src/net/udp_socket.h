#pragma once

#include <chrono>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "net/endpoint.h"

namespace remuda {

// A UDP socket on this computer only. Used by one thread at a time.
class UdpSocket {
 public:
  // Port 0 picks a free port. Nothing if the port is taken.
  static std::optional<UdpSocket> Open(uint16_t port);
  UdpSocket(UdpSocket&& other) noexcept;
  UdpSocket& operator=(UdpSocket&& other) noexcept;
  ~UdpSocket();

  uint16_t Port() const { return port_; }
  bool Send(Endpoint to, std::span<const uint8_t> bytes);
  // The next datagram, or nothing if none arrives in time.
  std::optional<std::pair<Endpoint, std::vector<uint8_t>>> Receive(
      std::chrono::milliseconds timeout);

 private:
  UdpSocket(uintptr_t handle, uint16_t port) : handle_(handle), port_(port) {}

  uintptr_t handle_;
  uint16_t port_;
};

}  // namespace remuda
