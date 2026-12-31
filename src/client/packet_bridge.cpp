#include "client/packet_bridge.h"

namespace remuda {
namespace {

// A packet starts with its own length in two bytes, which includes these two and one more. The
// game trusts a length below 3 and then reads far past the end, so it must never see one.
bool HasSaneLength(const std::vector<uint8_t>& packet) {
  if (packet.size() < 3) return false;
  const size_t length = size_t{packet[0]} << 8 | packet[1];
  return length >= 3 && length <= packet.size();
}

}  // namespace

std::optional<size_t> OutgoingLength(const uint8_t* packet, uint32_t extra) {
  // In 32 bits, because that is how the game adds them.
  const uint32_t length = (uint32_t{packet[0]} << 8 | packet[1]) + extra;
  if (length <= 3 || length > kMaxPayload) return std::nullopt;
  return length;
}

uint64_t PacketBridge::OnSendPacket(void* self, const GameAddress* to, const uint8_t* packet,
                                    uint32_t extra, SendPacketFn original) {
  const auto player = ToPlayerId(*to);
  const auto length = OutgoingLength(packet, extra);
  if (!player || !length || !relay_.SendGame(*player, {packet, *length})) {
    return original(self, to, packet, extra);
  }
  ++out_;
  return 0;  // what the game's own function returns when it has sent a packet
}

uint64_t PacketBridge::OnReceive(void* self, ReceiveFn original, UnpackFn unpack) {
  const uint64_t result = original(self);
  for (const Received& packet : relay_.TakeReceived()) {
    if (!HasSaneLength(packet.payload)) continue;
    const GameAddress from = ToGameAddress(packet.sender);
    unpack(self, &from, packet.payload.data(), static_cast<uint32_t>(packet.payload.size()));
    ++in_;
  }
  return result;
}

}  // namespace remuda
