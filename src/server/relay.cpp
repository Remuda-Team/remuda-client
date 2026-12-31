#include "server/relay.h"

#include <algorithm>
#include <iterator>

namespace remuda {
namespace {

Outgoing FromServer(Endpoint to, Kind kind, uint16_t id, uint64_t token,
                    std::vector<uint8_t> payload = {}) {
  return {to, Encode({kind, 0, id, token, std::move(payload)})};
}

}  // namespace

Relay::Relay(std::function<uint64_t()> newToken, std::function<void(const std::string&)> log)
    : newToken_(std::move(newToken)), log_(std::move(log)) {}

std::vector<Outgoing> Relay::OnDatagram(Endpoint from, std::span<const uint8_t> bytes,
                                        uint64_t nowMs) {
  auto message = Decode(bytes);
  if (message && message->kind == Kind::Hello) return OnHello(from, nowMs);

  const auto found = players_.find(from);
  if (found == players_.end()) return {};
  Player& player = found->second;

  const bool genuine =
      message && message->sender == player.id && message->token == player.token;
  if (genuine) {
    switch (message->kind) {
      case Kind::Ping:
        player.lastHeardMs = nowMs;
        return {FromServer(from, Kind::Ping, player.id, player.token)};
      case Kind::HostRequest:
        player.lastHeardMs = nowMs;
        return OnHostRequest(from, player);
      case Kind::GamePacket:
        player.lastHeardMs = nowMs;
        return OnGamePacket(player, std::move(*message));
      case Kind::Bye: return Disconnect(found, "left", false);
      case Kind::Hello:
      case Kind::Welcome:
      case Kind::HostAnswer: break;  // Only the server sends these.
    }
  }
  if (++player.badMessages < kMaxBadMessages) return {};
  return Disconnect(found, "sent too many bad messages", true);
}

std::vector<Outgoing> Relay::OnTick(uint64_t nowMs) {
  std::vector<Outgoing> out;
  for (;;) {
    const auto silent = std::ranges::find_if(players_, [&](const auto& entry) {
      const uint64_t heard = entry.second.lastHeardMs;
      return nowMs >= heard && nowMs - heard >= kSilenceMs;
    });
    if (silent == players_.end()) return out;
    // This may remove several players, so start the search again.
    auto more = Disconnect(silent, "went silent", true);
    std::ranges::move(more, std::back_inserter(out));
  }
}

std::vector<Outgoing> Relay::OnHello(Endpoint from, uint64_t nowMs) {
  auto found = players_.find(from);
  if (found == players_.end()) {
    // Ids are never used twice, so a late packet cannot reach the wrong player.
    if (players_.size() >= kMaxPlayers || lastId_ == UINT16_MAX) {
      return {FromServer(from, Kind::Bye, 0, 0)};
    }
    found = players_.emplace(from, Player{++lastId_, newToken_(), nowMs}).first;
    Log("player=" + std::to_string(lastId_) + " joined");
  }
  found->second.lastHeardMs = nowMs;
  return {FromServer(from, Kind::Welcome, found->second.id, found->second.token)};
}

std::vector<Outgoing> Relay::OnHostRequest(Endpoint from, const Player& player) {
  const bool approved = hostId_ == 0 || hostId_ == player.id;
  if (approved) hostId_ = player.id;
  Log("host request player=" + std::to_string(player.id) + (approved ? " approved" : " refused"));
  return {FromServer(from, Kind::HostAnswer, player.id, player.token,
                     {static_cast<uint8_t>(approved ? 1 : 0)})};
}

std::vector<Outgoing> Relay::OnGamePacket(const Player& player, Message message) {
  if (message.target == player.id) return {};
  const auto target = std::ranges::find_if(
      players_, [&](const auto& entry) { return entry.second.id == message.target; });
  // The target may have left a moment ago, so this is not held against the sender.
  if (target == players_.end()) return {};
  message.token = target->second.token;
  return {{target->first, Encode(message)}};
}

std::vector<Outgoing> Relay::Disconnect(Players::iterator player, const char* reason,
                                        bool tellThem) {
  std::vector<Outgoing> out;
  const auto [endpoint, gone] = *player;
  players_.erase(player);
  Log("player=" + std::to_string(gone.id) + " " + reason);
  if (tellThem) out.push_back(FromServer(endpoint, Kind::Bye, gone.id, gone.token));

  if (gone.id == hostId_) {
    hostId_ = 0;
    for (const auto& [to, other] : players_) {
      out.push_back(FromServer(to, Kind::Bye, other.id, other.token));
    }
    players_.clear();
    Log("the host is gone, session ended");
  }
  return out;
}

void Relay::Log(const std::string& text) const {
  if (log_) log_(text);
}

}  // namespace remuda
