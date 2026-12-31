#include "net/udp_socket.h"

#include <doctest/doctest.h>

#include <thread>

#include "server/run_relay.h"

using namespace remuda;
using namespace std::chrono_literals;

namespace {
using Bytes = std::vector<uint8_t>;
Endpoint Local(const UdpSocket& socket) { return {kLocalhost, socket.Port()}; }
}  // namespace

TEST_CASE("a datagram arrives whole, with the sender's address") {
  auto a = UdpSocket::Open(0);
  auto b = UdpSocket::Open(0);
  REQUIRE(a);
  REQUIRE(b);
  const Bytes big(1042, 0x7E);
  REQUIRE(a->Send(Local(*b), big));
  REQUIRE(a->Send(Local(*b), Bytes{}));
  const auto first = b->Receive(2s);
  REQUIRE(first);
  CHECK(first->first == Local(*a));
  CHECK(first->second == big);
  const auto second = b->Receive(2s);
  REQUIRE(second);
  CHECK(second->second.empty());
}

TEST_CASE("nothing to receive") {
  auto socket = UdpSocket::Open(0);
  REQUIRE(socket);
  CHECK_FALSE(socket->Receive(10ms).has_value());
}

TEST_CASE("a port that is taken cannot be opened again") {
  auto socket = UdpSocket::Open(0);
  REQUIRE(socket);
  CHECK_FALSE(UdpSocket::Open(socket->Port()).has_value());
}

TEST_CASE("sending to a program that is gone does not break the socket") {
  auto a = UdpSocket::Open(0);
  auto b = UdpSocket::Open(0);
  Endpoint gone;
  {
    auto c = UdpSocket::Open(0);
    gone = Local(*c);
  }
  // Windows reports the failure on the next receive, which must still get the next datagram.
  for (int i = 0; i < 3; ++i) a->Send(gone, Bytes{1});
  std::this_thread::sleep_for(50ms);
  b->Send(Local(*a), Bytes{2});
  const auto got = a->Receive(2s);
  REQUIRE(got);
  CHECK(got->second == Bytes{2});
}

TEST_CASE("the server answers over a real socket, survives junk, and stops when asked") {
  auto serverSocket = UdpSocket::Open(0);
  REQUIRE(serverSocket);
  const Endpoint server = Local(*serverSocket);
  Relay relay([] { return uint64_t{77}; });
  std::atomic<bool> stop = false;
  std::thread thread([&] { RunRelay(*serverSocket, relay, stop); });

  auto client = UdpSocket::Open(0);
  client->Send(server, Bytes(1400, 0xFF));  // longer than any real datagram
  client->Send(server, Bytes{});
  client->Send(server, Encode({Kind::Hello}));
  const auto answer = client->Receive(2s);
  const auto begin = std::chrono::steady_clock::now();
  stop = true;
  thread.join();
  CHECK(std::chrono::steady_clock::now() - begin < 1s);
  REQUIRE(answer);
  CHECK(Decode(answer->second) == Message{Kind::Welcome, 0, 1, 77, {}});
}
