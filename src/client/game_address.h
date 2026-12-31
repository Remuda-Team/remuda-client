#pragma once

#include <cstdint>
#include <optional>

namespace remuda {

// How the game stores a player's address. Remuda gives every player a made-up one that holds
// their Remuda ID, so the game never sees a real address.
struct GameAddress {
  uint32_t ip;
  uint16_t port;
  uint16_t padding = 0;  // the game copies all 8 bytes, so Remuda never leaves these unset
};
static_assert(sizeof(GameAddress) == 8);

constexpr uint32_t kGameNetwork = 0x0A520000;  // 10.82.x.x
constexpr uint16_t kGamePort = 29210;

constexpr GameAddress ToGameAddress(uint16_t id) { return {kGameNetwork | id, kGamePort}; }

// Nothing if the address is not one of ours.
constexpr std::optional<uint16_t> ToPlayerId(GameAddress address) {
  const auto id = static_cast<uint16_t>(address.ip);
  if (id == 0 || address.ip != ToGameAddress(id).ip || address.port != kGamePort) return std::nullopt;
  return id;
}

}  // namespace remuda
