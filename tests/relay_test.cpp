#include "server/relay.h"

#include <doctest/doctest.h>

#include <algorithm>

using namespace remuda;

namespace {
using Bytes = std::vector<uint8_t>;

struct Client {
  Endpoint endpoint;
  uint16_t id = 0;
  uint64_t token = 0;
};

struct Fixture {
  uint64_t nextToken = 1000;
  std::vector<std::string> log;
  Relay relay{[this] { return ++nextToken; }, [this](const std::string& line) { log.push_back(line); }};

  static Endpoint At(uint16_t n) { return {kLocalhost, static_cast<uint16_t>(5000 + n)}; }

  Client Join(uint16_t n, uint64_t now = 0) {
    const auto out = relay.OnDatagram(At(n), Encode({Kind::Hello}), now);
    REQUIRE(out.size() == 1);
    CHECK(out[0].to == At(n));
    const auto message = Decode(out[0].bytes);
    REQUIRE(message);
    REQUIRE(message->kind == Kind::Welcome);
    return {At(n), message->target, message->token};
  }
  std::vector<Outgoing> Send(const Client& from, Kind kind, uint16_t target = 0,
                             const Bytes& payload = {}, uint64_t now = 0) {
    return relay.OnDatagram(from.endpoint, Encode({kind, from.id, target, from.token, payload}), now);
  }
  bool Reaches(const Client& from, const Client& to, uint64_t now = 0) {
    return Send(from, Kind::GamePacket, to.id, {1}, now).size() == 1;
  }
};

int CountKind(const std::vector<Outgoing>& out, Kind kind) {
  return static_cast<int>(std::ranges::count_if(
      out, [&](const Outgoing& o) { return Decode(o.bytes)->kind == kind; }));
}
}  // namespace

TEST_CASE_FIXTURE(Fixture, "players get their own id and token, and the same ones if they ask again") {
  const auto alice = Join(1);
  const auto bob = Join(2);
  CHECK(alice.id != 0);
  CHECK(bob.id != alice.id);
  CHECK(bob.token != alice.token);
  const auto again = Join(1);
  CHECK(again.id == alice.id);
  CHECK(again.token == alice.token);
}

TEST_CASE_FIXTURE(Fixture, "an id is not used again after its player leaves") {
  const auto alice = Join(1);
  Send(alice, Kind::Bye);
  CHECK(Join(1).id != alice.id);
  CHECK(Join(2).id != alice.id);
}

TEST_CASE_FIXTURE(Fixture, "the seventeenth player is sent away, until someone leaves") {
  const auto first = Join(1);
  for (uint16_t n = 2; n <= 16; ++n) Join(n);
  const auto out = relay.OnDatagram(At(17), Encode({Kind::Hello}), 0);
  REQUIRE(out.size() == 1);
  CHECK(out[0].to == At(17));
  CHECK(Decode(out[0].bytes)->kind == Kind::Bye);
  Send(first, Kind::Bye);
  CHECK(Join(17).id == 17);
}

TEST_CASE_FIXTURE(Fixture, "a packet arrives unchanged, at its target only, without the sender's token") {
  const auto alice = Join(1);
  const auto bob = Join(2);
  Join(3);
  const Bytes sent = {0, 255, 7, 0};
  const auto out = Send(alice, Kind::GamePacket, bob.id, sent);
  REQUIRE(out.size() == 1);
  CHECK(out[0].to == bob.endpoint);
  CHECK(Decode(out[0].bytes) == Message{Kind::GamePacket, alice.id, bob.id, bob.token, sent});
}

TEST_CASE_FIXTURE(Fixture, "forged messages are dropped") {
  const auto alice = Join(1);
  const auto bob = Join(2);
  const auto carol = Join(3);
  // Bob says he is Alice, first with his own token and then with hers.
  CHECK(Send({bob.endpoint, alice.id, bob.token}, Kind::GamePacket, carol.id).empty());
  CHECK(Send({bob.endpoint, alice.id, alice.token}, Kind::GamePacket, carol.id).empty());
  CHECK(Send({bob.endpoint, bob.id, bob.token + 1}, Kind::GamePacket, carol.id).empty());
  // A stranger knows everything about Alice, but is somewhere else.
  CHECK(Send({At(9), alice.id, alice.token}, Kind::GamePacket, carol.id).empty());
  CHECK(Send({At(9), alice.id, alice.token}, Kind::Bye).empty());
  CHECK(Reaches(alice, bob));
}

TEST_CASE_FIXTURE(Fixture, "a packet for nobody is dropped and is not held against the sender") {
  const auto alice = Join(1);
  const auto bob = Join(2);
  for (int i = 0; i < 20; ++i) {
    CHECK(Send(alice, Kind::GamePacket, 999).empty());
    CHECK(Send(alice, Kind::GamePacket, 0).empty());
    CHECK(Send(alice, Kind::GamePacket, alice.id).empty());
  }
  CHECK(Reaches(alice, bob));
}

TEST_CASE_FIXTURE(Fixture, "the tenth bad message disconnects its sender") {
  const auto alice = Join(1);
  const auto bob = Join(2);
  const Bytes garbage = {1, 2, 3};
  for (int i = 0; i < 9; ++i) relay.OnDatagram(alice.endpoint, garbage, 0);
  CHECK(Reaches(alice, bob));
  // Only the server may send this kind, so it counts as bad too.
  const auto out = Send(alice, Kind::Welcome);
  CHECK(CountKind(out, Kind::Bye) == 1);
  CHECK_FALSE(Reaches(alice, bob));
  CHECK_FALSE(Reaches(bob, alice));
}

TEST_CASE_FIXTURE(Fixture, "one host at a time") {
  const auto alice = Join(1);
  const auto bob = Join(2);
  const auto answer = [&](const Client& client) {
    const auto out = Send(client, Kind::HostRequest);
    REQUIRE(out.size() == 1);
    CHECK(out[0].to == client.endpoint);
    const auto message = Decode(out[0].bytes);
    CHECK(message->kind == Kind::HostAnswer);
    CHECK(message->token == client.token);
    return message->payload;
  };
  CHECK(answer(alice) == Bytes{1});
  CHECK(answer(bob) == Bytes{0});
  CHECK(answer(alice) == Bytes{1});
  CHECK(std::ranges::count(log, "host request player=1 approved") == 2);
  CHECK(std::ranges::count(log, "host request player=2 refused") == 1);
}

TEST_CASE_FIXTURE(Fixture, "a ping is answered") {
  const auto alice = Join(1);
  const auto out = Send(alice, Kind::Ping);
  REQUIRE(out.size() == 1);
  CHECK(Decode(out[0].bytes) == Message{Kind::Ping, 0, alice.id, alice.token, {}});
}

TEST_CASE_FIXTURE(Fixture, "fifteen seconds of silence disconnects a player") {
  const auto alice = Join(1, 1000);
  const auto bob = Join(2, 1000);
  Send(bob, Kind::Ping, 0, {}, 10'000);
  CHECK(relay.OnTick(15'999).empty());
  const auto out = relay.OnTick(16'000);
  REQUIRE(out.size() == 1);
  CHECK(out[0].to == alice.endpoint);
  CHECK_FALSE(Reaches(alice, bob, 16'000));
  CHECK(Send(bob, Kind::Ping, 0, {}, 16'000).size() == 1);
}

TEST_CASE_FIXTURE(Fixture, "bad messages do not count as a sign of life") {
  const auto alice = Join(1, 0);
  relay.OnDatagram(alice.endpoint, Bytes{1}, 14'000);
  CHECK(relay.OnTick(15'000).size() == 1);
}

TEST_CASE_FIXTURE(Fixture, "the host leaving ends the session for everyone") {
  const auto alice = Join(1);
  const auto bob = Join(2);
  const auto carol = Join(3);
  Send(alice, Kind::HostRequest);
  SUBCASE("someone else leaving does not") {
    CHECK(Send(bob, Kind::Bye).empty());
    CHECK(Reaches(alice, carol));
  }
  SUBCASE("by saying goodbye") {
    const auto out = Send(alice, Kind::Bye);
    CHECK(out.size() == 2);
    CHECK(CountKind(out, Kind::Bye) == 2);
    CHECK_FALSE(Reaches(bob, carol));
    // The next session can have another host.
    const auto next = Join(2);
    CHECK(Decode(Send(next, Kind::HostRequest)[0].bytes)->payload == Bytes{1});
  }
  SUBCASE("by going silent") {
    Send(bob, Kind::Ping, 0, {}, 10'000);
    Send(carol, Kind::Ping, 0, {}, 10'000);
    CHECK(CountKind(relay.OnTick(15'000), Kind::Bye) == 3);
    CHECK_FALSE(Reaches(bob, carol, 15'000));
  }
}
