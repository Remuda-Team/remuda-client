#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace remuda {

enum class Kind : uint8_t { Hello = 1, Welcome, HostRequest, HostAnswer, GamePacket, Ping, Bye };

struct Message {
  Kind kind = Kind::Hello;
  uint16_t sender = 0;  // 0 means the server
  uint16_t target = 0;
  uint64_t token = 0;
  std::vector<uint8_t> payload;

  bool operator==(const Message&) const = default;
};

constexpr size_t kMaxPayload = 1024;
constexpr size_t kHeaderSize = 18;

// Little-endian: "RM", version 1, kind, sender (2), target (2), token (8), payload length (2),
// payload. The payload must not be longer than kMaxPayload.
std::vector<uint8_t> Encode(const Message& message);

// Nothing if the bytes are not exactly one well-formed datagram.
std::optional<Message> Decode(std::span<const uint8_t> bytes);

}  // namespace remuda
