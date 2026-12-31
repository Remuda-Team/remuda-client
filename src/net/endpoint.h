#pragma once

#include <compare>
#include <cstdint>

namespace remuda {

// An IPv4 address and port, both in the computer's own byte order.
struct Endpoint {
  uint32_t ip = 0;
  uint16_t port = 0;
  auto operator<=>(const Endpoint&) const = default;
};

constexpr uint32_t kLocalhost = 0x7F000001;

}  // namespace remuda
