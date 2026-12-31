#include "client/packet_bridge.h"

#include <doctest/doctest.h>

#include "local_server.h"
#include "support.h"

using namespace remuda;
using namespace std::chrono_literals;

namespace {
using Bytes = std::vector<uint8_t>;

// Stands in for the game's three functions and writes down how they are called.
std::vector<std::string> calls;
std::vector<Bytes> unpacked;
int gameObject;

uint64_t GameSend(void* self, const GameAddress* to, const uint8_t* packet, uint32_t extra) {
  CHECK(self == &gameObject);
  calls.push_back("send " + std::to_string(to->ip) + " " + std::to_string(packet[1]) + " " +
                  std::to_string(extra));
  return 7;
}
uint64_t GameReceive(void* self) {
  CHECK(self == &gameObject);
  calls.push_back("receive");
  return 0xabc01;
}
uint64_t GameUnpack(void* self, const GameAddress* from, const uint8_t* data, uint32_t length) {
  CHECK(self == &gameObject);
  CHECK(from->port == 29210);
  CHECK(from->padding == 0);
  calls.push_back("unpack from " + std::to_string(ToPlayerId(*from).value_or(0)));
  unpacked.emplace_back(data, data + length);
  return 0;
}

// A packet the way the game lays it out: its length in two bytes, then the rest.
Bytes Packet(uint16_t length, size_t total, uint8_t fill = 5) {
  Bytes bytes(total, fill);
  bytes[0] = static_cast<uint8_t>(length >> 8);
  bytes[1] = static_cast<uint8_t>(length);
  return bytes;
}

struct Pair {
  LocalServer server;
  RelayClient me{{20ms, 50ms, 300ms}};
  RelayClient other{{20ms, 50ms, 300ms}};
  PacketBridge bridge{me};
  Pair() {
    calls.clear();
    unpacked.clear();
    me.Start(server.Port());
    other.Start(server.Port());
    REQUIRE(Eventually([&] { return me.Connected() && other.Connected(); }));
  }
  uint64_t Send(const GameAddress& to, const Bytes& packet, uint32_t extra = 0) {
    return bridge.OnSendPacket(&gameObject, &to, packet.data(), extra, GameSend);
  }
  uint64_t Receive() { return bridge.OnReceive(&gameObject, GameReceive, GameUnpack); }
};

std::vector<Received> TakeOne(RelayClient& client) {
  std::vector<Received> got;
  Eventually([&] { return !(got = client.TakeReceived()).empty(); });
  return got;
}
}  // namespace

TEST_CASE("the length of an outgoing packet") {
  CHECK(OutgoingLength(Bytes{0x01, 0x00}.data(), 4) == 260);
  CHECK(OutgoingLength(Bytes{0x00, 0x03}.data(), 0) == std::nullopt);
  CHECK(OutgoingLength(Bytes{0x00, 0x03}.data(), 1) == 4);
  CHECK(OutgoingLength(Bytes{0x04, 0x00}.data(), 0) == 1024);
  CHECK(OutgoingLength(Bytes{0x04, 0x00}.data(), 1) == std::nullopt);
  // The game adds these in 32 bits, so this is 1 to it.
  CHECK(OutgoingLength(Bytes{0x00, 0x02}.data(), 0xffffffff) == std::nullopt);
}

TEST_CASE("a packet for a Remuda player goes through the relay and not to the game") {
  Pair pair;
  const Bytes packet = Packet(200, 210);
  CHECK(pair.Send(ToGameAddress(pair.other.Id()), packet, 10) == 0);
  CHECK(calls.empty());
  CHECK(pair.bridge.RelayedOut() == 1);
  const auto got = TakeOne(pair.other);
  REQUIRE(got.size() == 1);
  CHECK(got[0].sender == pair.me.Id());
  CHECK(got[0].payload == packet);
}

TEST_CASE("everything else goes to the game unchanged") {
  Pair pair;
  const GameAddress friends = ToGameAddress(pair.other.Id());
  CHECK(pair.Send({0xC0A80001, 29210}, Packet(200, 200), 10) == 7);  // not our address
  CHECK(pair.Send(friends, Packet(3, 4)) == 7);                       // too short
  CHECK(pair.Send(friends, Packet(1024, 1030), 1) == 7);              // too long
  CHECK(calls == std::vector<std::string>{"send 3232235521 200 10",
                                          "send " + std::to_string(friends.ip) + " 3 0",
                                          "send " + std::to_string(friends.ip) + " 0 1"});
  CHECK(pair.bridge.RelayedOut() == 0);
  std::this_thread::sleep_for(50ms);
  CHECK(pair.other.TakeReceived().empty());
}

TEST_CASE("arrived packets are given to the game in order, after its own receive") {
  Pair pair;
  CHECK(pair.Receive() == 0xabc01);
  CHECK(calls == std::vector<std::string>{"receive"});
  calls.clear();

  for (uint8_t i = 1; i <= 3; ++i) {
    REQUIRE(pair.other.SendGame(pair.me.Id(), Packet(static_cast<uint16_t>(3 + i), 3u + i, i)));
  }
  REQUIRE(Eventually([&] {
    pair.Receive();
    return unpacked.size() >= 3;
  }));
  CHECK(unpacked == std::vector<Bytes>{Packet(4, 4, 1), Packet(5, 5, 2), Packet(6, 6, 3)});
  CHECK(calls.front() == "receive");
  CHECK(calls.back() == "unpack from " + std::to_string(pair.other.Id()));
  CHECK(pair.bridge.RelayedIn() == 3);
}

TEST_CASE("a packet whose own length is impossible never reaches the game") {
  Pair pair;
  const Bytes bad[] = {{}, {0}, {0, 0, 0, 0}, {0, 2, 0x40, 0}, {0, 5, 0, 0}, {0xff, 0xff, 0, 0}};
  for (const Bytes& packet : bad) REQUIRE(pair.other.SendGame(pair.me.Id(), packet));
  REQUIRE(pair.other.SendGame(pair.me.Id(), Bytes{0, 3, 1, 9}));
  const auto arrived = [&] { return !unpacked.empty() && unpacked.back() == Bytes{0, 3, 1, 9}; };
  REQUIRE(Eventually([&] {
    pair.Receive();
    return arrived();
  }));
  CHECK(unpacked == std::vector<Bytes>{{0, 3, 1, 9}});
  CHECK(pair.bridge.RelayedIn() == 1);
}

TEST_CASE("without a relay the game's own function decides") {
  Pair pair;
  const GameAddress to = ToGameAddress(pair.other.Id());
  pair.server.Stop();
  REQUIRE(Eventually([&] { return !pair.me.Connected(); }));
  CHECK(pair.Send(to, Packet(200, 200)) == 7);
  CHECK(calls.size() == 1);
  CHECK(pair.Receive() == 0xabc01);
}
