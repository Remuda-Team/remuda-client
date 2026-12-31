#pragma once

#include <atomic>
#include <cstdint>
#include <optional>

#include "client/game_address.h"
#include "net/relay_client.h"

namespace remuda {

// How many bytes the game is about to send: the first two bytes of the packet, big-endian, plus
// `extra`. Empty if the game would not send it: 3 bytes or less, or more than 1,024.
std::optional<size_t> OutgoingLength(const uint8_t* packet, uint32_t extra);

// Carries the game's own packets through the relay. Everything that is not for a Remuda player
// goes to the game's original function, unchanged.
class PacketBridge {
 public:
  using SendPacketFn = uint64_t (*)(void* self, const GameAddress* to, const uint8_t* packet,
                                    uint32_t extra);
  using ReceiveFn = uint64_t (*)(void* self);
  using UnpackFn = uint64_t (*)(void* self, const GameAddress* from, const uint8_t* data,
                                uint32_t length);

  explicit PacketBridge(RelayClient& relay) : relay_(relay) {}

  uint64_t OnSendPacket(void* self, const GameAddress* to, const uint8_t* packet, uint32_t extra,
                        SendPacketFn original);
  // Gives every packet that has arrived to `unpack`, after the original has run.
  uint64_t OnReceive(void* self, ReceiveFn original, UnpackFn unpack);

  uint64_t RelayedOut() const { return out_; }
  uint64_t RelayedIn() const { return in_; }

 private:
  RelayClient& relay_;
  std::atomic<uint64_t> out_ = 0;
  std::atomic<uint64_t> in_ = 0;
};

}  // namespace remuda
