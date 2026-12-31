#include "client/session_bridge.h"

#include <doctest/doctest.h>

#include <cstring>

#include "local_server.h"
#include "support.h"

using namespace remuda;
using namespace std::chrono_literals;

namespace {

constexpr int kWaiting = 1;
constexpr int kFailed = 2;
constexpr int kSucceeded = 3;
constexpr int kHost = 0;
constexpr int kJoin = 5;

// Memory laid out like one of the game's requests or sessions.
struct Block {
  alignas(8) uint8_t bytes[0x700] = {};
  template <typename T>
  T Get(size_t at) const {
    T value;
    std::memcpy(&value, bytes + at, sizeof(value));
    return value;
  }
  template <typename T>
  void Put(size_t at, T value) {
    std::memcpy(bytes + at, &value, sizeof(value));
  }
};

int originalCalls;
uint64_t GameDoCmd(void*, void*) {
  ++originalCalls;
  return 0xab00;  // false: only the lowest byte counts
}
bool IsTrue(uint64_t result) { return static_cast<uint8_t>(result) != 0; }

struct HostArguments {
  void* session;
  void* player;
  int mode;
  int publicSlots;
  int privateSlots;
  void* attributes;
  uint32_t flags;
  void* data;
  uint32_t size;
  void* status;
  bool operator==(const HostArguments&) const = default;
} seen;
uint64_t hostResult;
uint64_t GameSessionHost(void* session, void* player, int mode, int publicSlots, int privateSlots,
                         void* attributes, uint32_t flags, void* data, uint32_t size,
                         void* status) {
  seen = {session, player, mode, publicSlots, privateSlots, attributes, flags, data, size, status};
  return hostResult;
}

struct Session {
  uint8_t before[0xca0] = {};
  Block inner;
};

struct Fixture {
  LocalServer server;
  RelayClient relay{{20ms, 50ms, 60s}};
  std::vector<std::string> log;
  SessionBridge bridge{relay, [this](const std::string& line) { log.push_back(line); }};
  Session session;
  Block& inner = session.inner;
  Block request;
  int32_t overall[2] = {0, 77};

  Fixture() {
    originalCalls = 0;
    relay.Start(server.Port());
    REQUIRE(Eventually([&] { return relay.Connected(); }));
    Fill(request, kHost);
  }
  void Fill(Block& block, int type) {
    block.Put(0x8, type);
    block.Put(0x10, static_cast<void*>(inner.bytes));
    block.Put(0x18, static_cast<void*>(overall));
  }
  // What happens when the player asks to host.
  void Arm() {
    bridge.Arm();
    hostResult = 1;
    CHECK(IsTrue(bridge.OnSessionHost(&session, nullptr, 2, 16, 0, nullptr, 0, nullptr, 0, nullptr,
                                      GameSessionHost)));
  }
  bool DoCmd(Block& block) {
    return IsTrue(bridge.OnDoCmd(inner.bytes, block.bytes, GameDoCmd));
  }
  int State(const Block& block) const { return block.Get<int32_t>(0x28); }
  // Frames at the same moment, so that nothing times out.
  bool EventuallyState(const Block& block, int state, uint64_t now = 1000) {
    return Eventually([&] {
      bridge.OnFrame(now);
      return State(block) == state;
    });
  }
  // What the game does when a request has ended.
  void Clear() { inner.Put(0x6f0, uint64_t{0}); }
  void Host() {
    Arm();
    REQUIRE(DoCmd(request));
    REQUIRE(EventuallyState(request, kSucceeded));
    Clear();
  }
};

}  // namespace

TEST_CASE("not armed: the game decides") {
  Fixture f;
  CHECK_FALSE(f.DoCmd(f.request));
  CHECK(originalCalls == 1);
  CHECK(f.State(f.request) == 0);
  CHECK(f.inner.Get<uint64_t>(0x6f0) == 0);
}

TEST_CASE("a host request waits, then succeeds when the server agrees") {
  Fixture f;
  f.Arm();
  CHECK(f.DoCmd(f.request));
  CHECK(originalCalls == 0);
  // Exactly what the game's own function does when it accepts a request.
  CHECK(f.State(f.request) == kWaiting);
  CHECK(f.overall[0] == kWaiting);
  CHECK(f.overall[1] == 0);
  CHECK(f.inner.Get<void*>(0x6f0) == f.request.bytes);

  CHECK(f.EventuallyState(f.request, kSucceeded));
  CHECK(f.request.Get<int32_t>(0x2c) == 0);
  CHECK(f.log == std::vector<std::string>{"attempt session_host result=1", "request host waiting",
                                          "request host result=yes"});
  // The game moves the overall status itself.
  CHECK(f.overall[0] == kWaiting);
}

TEST_CASE("a host request fails when somebody else hosts, and the bridge disarms") {
  Fixture f;
  RelayClient first({20ms, 50ms, 60s});
  first.Start(f.server.Port());
  REQUIRE(Eventually([&] { return first.Connected(); }));
  first.RequestHost();
  REQUIRE(Eventually([&] { return first.TakeHostAnswer() == true; }));

  f.Arm();
  CHECK(f.DoCmd(f.request));
  CHECK(f.EventuallyState(f.request, kFailed));
  CHECK(f.log.back() == "request host result=no");
  CHECK(f.bridge.CurrentStage() == SessionBridge::Stage::Idle);
  f.Clear();
  CHECK_FALSE(f.DoCmd(f.request));
  CHECK(originalCalls == 1);
}

TEST_CASE("without an answer a host request fails after five seconds") {
  Fixture f;
  f.server.Stop();
  std::this_thread::sleep_for(50ms);
  f.Arm();
  CHECK(f.DoCmd(f.request));
  f.bridge.OnFrame(10'000);
  f.bridge.OnFrame(14'999);
  CHECK(f.State(f.request) == kWaiting);
  f.bridge.OnFrame(15'000);
  CHECK(f.State(f.request) == kFailed);
  CHECK(f.log.back() == "request host result=timeout");
  CHECK(f.bridge.Session() == nullptr);
  f.Clear();
  CHECK_FALSE(f.DoCmd(f.request));
}

TEST_CASE("a request the game has dropped is never written to") {
  Fixture f;
  f.Arm();
  CHECK(f.DoCmd(f.request));
  f.Clear();
  std::memset(f.request.bytes, 0xdd, sizeof(f.request.bytes));
  const Block freed = f.request;
  std::this_thread::sleep_for(100ms);
  f.bridge.OnFrame(1'000);
  f.bridge.OnFrame(20'000);
  CHECK(std::memcmp(freed.bytes, f.request.bytes, sizeof(freed.bytes)) == 0);
  CHECK(f.log.back() == "request host result=dropped");
  // The attempt is over.
  Block next;
  f.Fill(next, kHost);
  CHECK_FALSE(f.DoCmd(next));
}

TEST_CASE("the host's own join succeeds on the next frame, and then the bridge disarms") {
  Fixture f;
  f.Host();
  Block join;
  f.Fill(join, kJoin);
  CHECK(f.DoCmd(join));
  CHECK(f.State(join) == kWaiting);
  f.bridge.OnFrame(1'001);
  CHECK(f.State(join) == kSucceeded);
  CHECK(f.log.back() == "request join result=yes");
  CHECK(originalCalls == 0);
  f.Clear();
  Block again;
  f.Fill(again, kJoin);
  CHECK_FALSE(f.DoCmd(again));
  CHECK(originalCalls == 1);
}

TEST_CASE("a join without hosting first, or for another session, goes to the game") {
  Fixture f;
  Block join;
  f.Fill(join, kJoin);
  f.Arm();
  CHECK_FALSE(f.DoCmd(join));
  f.Host();
  Block otherSession;
  CHECK_FALSE(IsTrue(f.bridge.OnDoCmd(otherSession.bytes, join.bytes, GameDoCmd)));
  CHECK(originalCalls == 2);
}

TEST_CASE("every other request goes to the game, even while armed") {
  Fixture f;
  f.Arm();
  for (int type : {-1, 1, 2, 3, 4, 6, 7, 8, 9, 10, 11}) {
    Block other;
    f.Fill(other, type);
    CHECK_FALSE(f.DoCmd(other));
    CHECK(f.State(other) == 0);
  }
  CHECK(originalCalls == 11);
}

TEST_CASE("only an armed bridge changes the mode, only from 2 to 0, and nothing else") {
  Fixture f;
  int things[5];
  hostResult = 0x101;
  const auto host = [&](int mode) {
    return f.bridge.OnSessionHost(&things[0], &things[1], mode, 16, 3, &things[2], 8, &things[3], 9,
                                  &things[4], GameSessionHost);
  };
  const auto with = [&](int mode) {
    return HostArguments{&things[0], &things[1], mode, 16, 3, &things[2], 8, &things[3], 9, &things[4]};
  };
  CHECK(host(2) == 0x101);
  CHECK(seen == with(2));
  f.bridge.Arm();
  host(1);
  CHECK(seen == with(1));
  CHECK(f.bridge.Session() == nullptr);
  CHECK(host(2) == 0x101);
  CHECK(seen == with(0));
  CHECK(f.bridge.Session() == &things[0]);
}

TEST_CASE("the bridge disarms when the game refuses to host") {
  Fixture f;
  hostResult = 0x100;
  f.bridge.Arm();
  f.bridge.OnSessionHost(nullptr, nullptr, 2, 16, 0, nullptr, 0, nullptr, 0, nullptr, GameSessionHost);
  CHECK_FALSE(f.DoCmd(f.request));
  CHECK(f.log.back() == "attempt session_host result=0");
}

TEST_CASE("a host request for another session goes to the game") {
  Fixture f;
  f.Arm();
  Session other;
  CHECK_FALSE(IsTrue(f.bridge.OnDoCmd(other.inner.bytes, f.request.bytes, GameDoCmd)));
  CHECK(originalCalls == 1);
  CHECK(f.DoCmd(f.request));
}

TEST_CASE("an attempt the game does not carry on with ends after five seconds") {
  Fixture f;
  f.Arm();
  f.bridge.OnFrame(1'000);
  f.bridge.OnFrame(5'999);
  CHECK(f.bridge.CurrentStage() == SessionBridge::Stage::Armed);
  f.bridge.OnFrame(6'000);
  CHECK(f.bridge.CurrentStage() == SessionBridge::Stage::Idle);
  CHECK(f.log.back() == "attempt expired stage=armed");
  CHECK_FALSE(f.DoCmd(f.request));

  f.Host();
  f.bridge.OnFrame(10'000);
  f.bridge.OnFrame(15'000);
  CHECK(f.log.back() == "attempt expired stage=hosted");
  // The game did make this session, so it still counts as ours.
  CHECK(f.bridge.Session() == &f.session);
  Block join;
  f.Fill(join, kJoin);
  CHECK_FALSE(f.DoCmd(join));
}

TEST_CASE("stopping fails the waiting request on the next frame and allows no new attempt") {
  Fixture f;
  f.server.Stop();
  f.Arm();
  CHECK(f.DoCmd(f.request));
  f.bridge.BeginStop();
  CHECK(f.State(f.request) == kWaiting);
  CHECK(f.bridge.CurrentStage() == SessionBridge::Stage::Hosting);
  f.bridge.OnFrame(1'000);
  CHECK(f.State(f.request) == kFailed);
  CHECK(f.bridge.CurrentStage() == SessionBridge::Stage::Idle);
  CHECK(f.log.back() == "request host result=stopped");
  f.Clear();
  f.bridge.Arm();
  CHECK(f.bridge.CurrentStage() == SessionBridge::Stage::Idle);
}

TEST_CASE("stopping before the game has sent its request needs no frame") {
  Fixture f;
  f.Arm();
  f.bridge.BeginStop();
  CHECK(f.bridge.CurrentStage() == SessionBridge::Stage::Idle);
  CHECK_FALSE(f.DoCmd(f.request));
}
