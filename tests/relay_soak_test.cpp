#include <doctest/doctest.h>

#include <memory>
#include <set>

#include "lossy_link.h"
#include "server/relay.h"

using namespace remuda;

namespace {
using Bytes = std::vector<uint8_t>;

constexpr double kLoss = 0.02;
constexpr uint32_t kDelayMs = 100;
constexpr uint32_t kJitterMs = 20;

struct Player {
  Endpoint endpoint;
  uint16_t id;
  uint64_t token;
  LossyLink up;
  LossyLink down;
  std::mt19937 random;
  // What has arrived, as sender and number.
  std::set<std::pair<uint16_t, uint32_t>> got;
  std::map<uint16_t, uint32_t> newest;
};

struct Result {
  size_t arrived = 0;
  int wrong = 0;       // for someone else, or from someone who never sent it
  int changed = 0;
  int twice = 0;
  int outOfOrder = 0;
};

// The payload depends on who sent it, to whom, and its number, so any mix-up shows.
Bytes Payload(uint16_t from, uint16_t to, uint32_t number) {
  std::mt19937 random(from * 1'000'003u ^ to * 7919u ^ number);
  Bytes bytes(8 + random() % 200);
  for (auto& byte : bytes) byte = static_cast<uint8_t>(random());
  for (int i = 0; i < 4; ++i) bytes[i] = static_cast<uint8_t>(number >> (8 * i));
  return bytes;
}

Result Run(uint16_t count, uint32_t packetsEach) {
  uint64_t token = 0;
  Relay relay([&] { return ++token; });
  std::vector<std::unique_ptr<Player>> players;
  std::map<Endpoint, Player*> byEndpoint;
  for (uint16_t i = 0; i < count; ++i) {
    // Joining is tested elsewhere. Here everyone starts connected.
    const Endpoint endpoint{kLocalhost, static_cast<uint16_t>(6000 + i)};
    const auto welcome = Decode(relay.OnDatagram(endpoint, Encode({Kind::Hello}), 0).at(0).bytes);
    players.push_back(std::make_unique<Player>(
        endpoint, welcome->target, welcome->token, LossyLink(100 + i, kLoss, kDelayMs, kJitterMs),
        LossyLink(200 + i, kLoss, kDelayMs, kJitterMs), std::mt19937(300 + i)));
    byEndpoint[endpoint] = players.back().get();
  }

  Result result;
  const auto deliver = [&](const std::vector<Outgoing>& out, uint64_t now) {
    for (const auto& one : out) byEndpoint.at(one.to)->down.Send(one.bytes, now);
  };
  // One packet per player per millisecond, then time for the last ones to arrive.
  for (uint64_t now = 0; now < packetsEach + 1000; ++now) {
    for (const auto& player : players) {
      if (now < packetsEach) {
        const auto number = static_cast<uint32_t>(now);
        size_t other = player->random() % (players.size() - 1);
        if (players[other]->id >= player->id) ++other;
        const uint16_t to = players[other]->id;
        player->up.Send(Encode({Kind::GamePacket, player->id, to, player->token,
                                Payload(player->id, to, number)}),
                        now);
      }
      for (const auto& bytes : player->up.Receive(now)) {
        deliver(relay.OnDatagram(player->endpoint, bytes, now), now);
      }
      for (const auto& bytes : player->down.Receive(now)) {
        const auto message = Decode(bytes);
        if (!message || message->kind != Kind::GamePacket || message->target != player->id ||
            message->token != player->token) {
          ++result.wrong;
          continue;
        }
        uint32_t number = 0;
        for (int i = 0; i < 4; ++i) number |= uint32_t{message->payload.at(i)} << (8 * i);
        if (message->payload != Payload(message->sender, player->id, number)) ++result.changed;
        if (!player->got.emplace(message->sender, number).second) ++result.twice;
        uint32_t& newest = player->newest[message->sender];
        if (number < newest) ++result.outOfOrder;
        newest = std::max(newest, number);
      }
    }
    deliver(relay.OnTick(now), now);
  }
  for (const auto& player : players) result.arrived += player->got.size();
  return result;
}

void CheckResult(const Result& result, double sent) {
  CHECK(result.wrong == 0);
  CHECK(result.changed == 0);
  CHECK(result.twice == 0);
  // Two legs, each losing 2%, leave about 96%.
  CHECK(static_cast<double>(result.arrived) / sent > 0.95);
  CHECK(static_cast<double>(result.arrived) / sent < 0.97);
  // Otherwise this did not test what it is for.
  CHECK(result.outOfOrder > 0);
}
}  // namespace

TEST_CASE("two players on a bad connection") { CheckResult(Run(2, 10'000), 20'000); }

TEST_CASE("sixteen players on a bad connection") { CheckResult(Run(16, 1'000), 16'000); }
