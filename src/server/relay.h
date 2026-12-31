#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "net/endpoint.h"
#include "net/wire.h"

namespace remuda {

struct Outgoing {
  Endpoint to;
  std::vector<uint8_t> bytes;
};

// The rules of the relay, with no sockets and no clock of its own. It passes game packets on
// without looking inside them.
class Relay {
 public:
  static constexpr size_t kMaxPlayers = 16;
  static constexpr int kMaxBadMessages = 10;
  static constexpr uint64_t kSilenceMs = 15'000;

  // `newToken` must give numbers that cannot be guessed, and never 0. `log` may be empty.
  explicit Relay(std::function<uint64_t()> newToken,
                 std::function<void(const std::string&)> log = {});

  std::vector<Outgoing> OnDatagram(Endpoint from, std::span<const uint8_t> bytes, uint64_t nowMs);

  // Call this a few times a second. Disconnects players that have gone silent.
  std::vector<Outgoing> OnTick(uint64_t nowMs);

 private:
  struct Player {
    uint16_t id;
    uint64_t token;
    uint64_t lastHeardMs;
    int badMessages = 0;
  };
  using Players = std::map<Endpoint, Player>;

  std::vector<Outgoing> OnHello(Endpoint from, uint64_t nowMs);
  std::vector<Outgoing> OnHostRequest(Endpoint from, const Player& player);
  std::vector<Outgoing> OnGamePacket(const Player& player, Message message);
  // Removes a player. If it was the host, everyone else is sent away too.
  std::vector<Outgoing> Disconnect(Players::iterator player, const char* reason, bool tellThem);
  void Log(const std::string& text) const;

  std::function<uint64_t()> newToken_;
  std::function<void(const std::string&)> log_;
  Players players_;
  uint16_t lastId_ = 0;
  uint16_t hostId_ = 0;  // 0 means nobody
};

}  // namespace remuda
