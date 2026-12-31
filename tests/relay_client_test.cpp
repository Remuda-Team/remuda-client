#include "net/relay_client.h"

#include <doctest/doctest.h>

#include <memory>

#include "client/game_address.h"
#include "server/run_relay.h"
#include "support.h"

using namespace remuda;
using namespace std::chrono_literals;

namespace {
using Bytes = std::vector<uint8_t>;

constexpr RelayClient::Timing kFast{20ms, 50ms, 300ms};

// The real relay, on a free port.
class LocalServer {
 public:
  explicit LocalServer(uint16_t port = 0) : socket_(UdpSocket::Open(port)) {
    REQUIRE(socket_);
    thread_ = std::thread([this] { RunRelay(*socket_, relay_, stop_); });
  }
  ~LocalServer() { Stop(); }
  void Stop() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
    socket_.reset();
  }
  uint16_t Port() const { return socket_->Port(); }

 private:
  std::optional<UdpSocket> socket_;
  uint64_t token_ = 500;
  Relay relay_{[this] { return ++token_; }};
  std::atomic<bool> stop_ = false;
  std::thread thread_;
};

std::vector<Received> TakeEventually(RelayClient& client, size_t count) {
  std::vector<Received> all;
  Eventually([&] {
    for (auto& one : client.TakeReceived()) all.push_back(std::move(one));
    return all.size() >= count;
  });
  return all;
}
}  // namespace

TEST_CASE("addresses round trip, and other addresses are not ours") {
  for (int id : {1, 255, 256, 65535}) {
    CHECK(ToPlayerId(ToGameAddress(static_cast<uint16_t>(id))) == id);
  }
  CHECK(ToGameAddress(0x0102) == GameAddress{0x0A520102, 29210});
  CHECK_FALSE(ToPlayerId({0xC0A80001, 29210}).has_value());  // a home network
  CHECK_FALSE(ToPlayerId({0x0A520001, 29211}).has_value());  // another port
  CHECK_FALSE(ToPlayerId({0x0A520000, 29210}).has_value());  // nobody
}

TEST_CASE("a full queue drops the oldest") {
  BoundedQueue<int, 4096> queue;
  for (int i = 0; i < 5000; ++i) queue.Push(i);
  const auto items = queue.TakeAll();
  REQUIRE(items.size() == 4096);
  CHECK(items.front() == 904);
  CHECK(items.back() == 4999);
  CHECK(queue.TakeAll().empty());
}

TEST_CASE("packets reach the other client once, unchanged and in order") {
  LocalServer server;
  RelayClient alice(kFast);
  RelayClient bob(kFast);
  alice.Start(server.Port());
  bob.Start(server.Port());
  REQUIRE(Eventually([&] { return alice.Connected() && bob.Connected(); }));
  CHECK(alice.Id() != bob.Id());

  CHECK(alice.SendGame(bob.Id(), Bytes{1, 2, 3}));
  CHECK(alice.SendGame(bob.Id(), Bytes(1024, 9)));
  CHECK_FALSE(alice.SendGame(bob.Id(), Bytes(1025, 9)));
  const auto got = TakeEventually(bob, 2);
  std::this_thread::sleep_for(50ms);
  CHECK(bob.TakeReceived().empty());
  REQUIRE(got.size() == 2);
  CHECK(got[0].sender == alice.Id());
  CHECK(got[0].payload == Bytes{1, 2, 3});
  CHECK(got[1].payload == Bytes(1024, 9));
  CHECK(alice.TakeReceived().empty());
}

TEST_CASE("only one client may host") {
  LocalServer server;
  RelayClient alice(kFast);
  RelayClient bob(kFast);
  alice.Start(server.Port());
  bob.Start(server.Port());
  REQUIRE(Eventually([&] { return alice.Connected() && bob.Connected(); }));
  const auto ask = [](RelayClient& client) {
    std::optional<bool> answer;
    client.RequestHost();
    Eventually([&] { return (answer = client.TakeHostAnswer()).has_value(); });
    CHECK_FALSE(client.TakeHostAnswer().has_value());
    return answer;
  };
  CHECK_FALSE(alice.TakeHostAnswer().has_value());
  CHECK(ask(alice) == true);
  CHECK(ask(bob) == false);
}

TEST_CASE("the server is started after the client") {
  uint16_t port = 0;
  { port = LocalServer().Port(); }
  RelayClient client(kFast);
  const auto begin = std::chrono::steady_clock::now();
  client.Start(port);
  client.RequestHost();
  CHECK(std::chrono::steady_clock::now() - begin < 100ms);
  std::this_thread::sleep_for(100ms);
  CHECK_FALSE(client.Connected());
  CHECK_FALSE(client.SendGame(1, Bytes{1}));
  LocalServer server(port);
  CHECK(Eventually([&] { return client.Connected(); }));
}

TEST_CASE("a connection survives doing nothing, and is lost when the server stops") {
  LocalServer server;
  RelayClient client(kFast);
  client.Start(server.Port());
  REQUIRE(Eventually([&] { return client.Connected(); }));
  const uint16_t id = client.Id();
  std::this_thread::sleep_for(600ms);  // twice the time after which silence counts as lost
  CHECK(client.Id() == id);

  const uint16_t port = server.Port();
  server.Stop();
  CHECK(Eventually([&] { return !client.Connected(); }, 1s));
  CHECK_FALSE(client.SendGame(1, Bytes{1}));

  // It must not come back by itself under a new ID, because the game still uses the old one.
  LocalServer next(port);
  std::this_thread::sleep_for(200ms);
  CHECK_FALSE(client.Connected());
}

TEST_CASE("stopping tells the server, so the session ends for the others") {
  LocalServer server;
  RelayClient host(kFast);
  RelayClient guest(kFast);
  host.Start(server.Port());
  guest.Start(server.Port());
  REQUIRE(Eventually([&] { return host.Connected() && guest.Connected(); }));
  host.RequestHost();
  REQUIRE(Eventually([&] { return host.TakeHostAnswer() == true; }));
  host.Stop();
  CHECK_FALSE(host.Connected());
  // Far sooner than the server would notice silence.
  CHECK(Eventually([&] { return !guest.Connected(); }, 200ms));
}

TEST_CASE("messages that are not from our server are ignored") {
  auto server = UdpSocket::Open(0);
  auto stranger = UdpSocket::Open(0);
  RelayClient client(kFast);
  client.Start(server->Port());
  const auto hello = server->Receive(2s);
  REQUIRE(hello);
  const Endpoint to = hello->first;
  stranger->Send(to, Encode({Kind::Welcome, 0, 66, 1, {}}));
  std::this_thread::sleep_for(50ms);
  CHECK_FALSE(client.Connected());

  server->Send(to, Encode({Kind::Welcome, 0, 5, 42, {}}));
  REQUIRE(Eventually([&] { return client.Id() == 5; }));
  stranger->Send(to, Encode({Kind::GamePacket, 6, 5, 42, {1}}));  // knows the token
  server->Send(to, Encode({Kind::GamePacket, 6, 5, 41, {2}}));    // wrong token
  server->Send(to, Encode({Kind::Bye, 0, 5, 41, {}}));            // wrong token
  server->Send(to, Bytes{1, 2, 3});
  server->Send(to, Encode({Kind::GamePacket, 6, 5, 42, {3}}));
  const auto got = TakeEventually(client, 1);
  REQUIRE(got.size() == 1);
  CHECK(got[0].payload == Bytes{3});
  CHECK(client.Id() == 5);
}
