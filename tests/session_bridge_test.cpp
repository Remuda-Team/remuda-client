#include "session/session_bridge.h"

#include <doctest/doctest.h>

#include <cstring>
#include <string>
#include <tuple>
#include <vector>

using namespace remuda;
using namespace std::chrono_literals;
using Stage = SessionBridge::Stage;

namespace {
constexpr int kWaiting = 1, kFailed = 2, kSucceeded = 3, kHost = 0, kJoin = 5;

struct Block {
  alignas(8) std::uint8_t bytes[0x700]{};
  template <typename T>
  T Get(std::size_t at) const {
    T value;
    std::memcpy(&value, bytes + at, sizeof value);
    return value;
  }
  template <typename T>
  void Put(std::size_t at, T value) {
    std::memcpy(bytes + at, &value, sizeof value);
  }
  int State() const { return Get<std::int32_t>(0x28); }
};
struct Session {
  alignas(8) std::uint8_t before[0xca0]{};
  Block inner;
};

int g_original = 0;
// The game says "no": only the lowest byte counts.
std::uint64_t GameDoCmd(void*, void*) { return ++g_original, 0xab00; }
bool Yes(std::uint64_t result) { return static_cast<std::uint8_t>(result) != 0; }

using HostArguments = std::tuple<void*, void*, int, int, int, const void*, std::uint32_t, void*, std::uint32_t, void*>;
HostArguments g_seen;
std::uint64_t g_host_result = 1;
std::uint64_t GameHost(void* a, void* b, int c, int d, int e, const void* f, std::uint32_t g, void* h, std::uint32_t i, void* j) {
  g_seen = {a, b, c, d, e, f, g, h, i, j};
  return g_host_result;
}

struct Fixture {
  std::optional<bool> decision = true;
  std::vector<std::string> log;
  SessionBridge bridge{[this] { return decision; }, [this](std::string_view line) { log.emplace_back(line); }};
  Session session;
  Block request;
  std::int32_t caller[2] = {0, 77};
  Fixture() {
    g_original = 0;
    g_host_result = 1;
    Fill(request, kHost);
  }
  void Fill(Block& block, int type) {
    block.Put(0x8, type);
    block.Put(0x18, static_cast<void*>(caller));
  }
  void Arm() {
    bridge.Arm();
    CHECK(Yes(bridge.OnHost(&session, nullptr, 2, 16, 0, nullptr, 0, nullptr, 0, nullptr, GameHost)));
  }
  bool DoCmd(Block& block) { return Yes(bridge.OnDoCmd(session.inner.bytes, block.bytes, GameDoCmd)); }
  void Clear() { session.inner.Put(0x6f0, std::uint64_t{0}); }  // the game does this when a request ends
  void Host() {
    Arm();
    REQUIRE(DoCmd(request));
    bridge.OnFrame(1s);
    REQUIRE(request.State() == kSucceeded);
    Clear();
  }
};
}  // namespace

TEST_CASE("the game decides while Remuda did not start a session") {
  Fixture f;
  CHECK_FALSE(f.DoCmd(f.request));
  CHECK(g_original == 1);
  CHECK(f.request.State() == 0);
  CHECK(f.session.inner.Get<std::uint64_t>(0x6f0) == 0u);
}

TEST_CASE("a host request waits for the decision, and then succeeds") {
  Fixture f;
  f.decision.reset();
  f.Arm();
  CHECK(f.DoCmd(f.request));
  CHECK(g_original == 0);
  CHECK(f.request.State() == kWaiting);
  CHECK(f.caller[0] == kWaiting);
  CHECK(f.caller[1] == 0);
  CHECK(f.session.inner.Get<void*>(0x6f0) == f.request.bytes);
  f.bridge.OnFrame(1s);
  CHECK(f.request.State() == kWaiting);
  f.decision = true;
  f.bridge.OnFrame(2s);
  CHECK(f.request.State() == kSucceeded);
  CHECK(f.request.Get<std::int32_t>(0x2c) == 0);
  CHECK(f.caller[0] == kWaiting);  // the game changes this one by itself
  CHECK(f.bridge.Session() == &f.session);
}

TEST_CASE("a refused or missing decision fails the request, and the attempt ends") {
  Fixture f;
  SUBCASE("refused") {
    f.decision = false;
    f.Arm();
    CHECK(f.DoCmd(f.request));
    f.bridge.OnFrame(1s);
    CHECK(f.log.back() == "session request=host result=no");
  }
  SUBCASE("no answer in 5 seconds") {
    f.decision.reset();
    f.Arm();
    CHECK(f.DoCmd(f.request));
    f.bridge.OnFrame(10s);
    f.bridge.OnFrame(14'999ms);
    CHECK(f.request.State() == kWaiting);
    f.bridge.OnFrame(15s);
    CHECK(f.log.back() == "session request=host result=timeout");
  }
  CHECK(f.request.State() == kFailed);
  CHECK(f.bridge.Session() == nullptr);
  f.Clear();
  CHECK_FALSE(f.DoCmd(f.request));
}

TEST_CASE("a request that the game dropped is never written to") {
  Fixture f;
  f.Arm();
  CHECK(f.DoCmd(f.request));
  f.Clear();
  std::memset(f.request.bytes, 0xdd, sizeof f.request.bytes);
  const Block before = f.request;
  f.bridge.OnFrame(1s);
  CHECK(std::memcmp(before.bytes, f.request.bytes, sizeof before.bytes) == 0);
  CHECK(f.log.back() == "session request=host result=dropped");
  CHECK(f.bridge.Current() == Stage::Idle);
}

TEST_CASE("the host joins its own session one time") {
  Fixture f;
  Block early, join, again;
  for (Block* block : {&early, &join, &again}) f.Fill(*block, kJoin);
  f.Arm();
  CHECK_FALSE(f.DoCmd(early));  // not before the host request
  f.Host();
  Block other;
  CHECK_FALSE(Yes(f.bridge.OnDoCmd(other.bytes, join.bytes, GameDoCmd)));  // not for another session
  CHECK(f.DoCmd(join));
  f.bridge.OnFrame(1001ms);
  CHECK(join.State() == kSucceeded);
  CHECK(f.bridge.Session() == &f.session);
  f.Clear();
  CHECK_FALSE(f.DoCmd(again));
}

TEST_CASE("all other requests go to the game") {
  Fixture f;
  f.Arm();
  for (const int type : {-1, 1, 2, 3, 4, 6, 7, 8, 9, 10, 11}) {
    Block other;
    f.Fill(other, type);
    CHECK_FALSE(f.DoCmd(other));
    CHECK(other.State() == 0);
  }
  CHECK(g_original == 11);
}

TEST_CASE("the mode changes only for our session, and nothing else changes") {
  Fixture f;
  int things[5]{};
  g_host_result = 0x101;
  const auto host = [&](int mode) {
    return f.bridge.OnHost(&things[0], &things[1], mode, 16, 3, &things[2], 8, &things[3], 9, &things[4], GameHost);
  };
  const auto with = [&](int mode) { return HostArguments{&things[0], &things[1], mode, 16, 3, &things[2], 8, &things[3], 9, &things[4]}; };
  CHECK(host(2) == 0x101u);
  CHECK((g_seen == with(2)));
  f.bridge.Arm();
  host(1);
  CHECK((g_seen == with(1)));
  CHECK(f.bridge.Session() == nullptr);
  CHECK(host(2) == 0x101u);
  CHECK((g_seen == with(0)));
  CHECK(f.bridge.Session() == &things[0]);
}

TEST_CASE("the attempt ends when the game does not start to host, or does not continue") {
  Fixture f;
  SUBCASE("refused") {
    g_host_result = 0x100;
    f.bridge.Arm();
    f.bridge.OnHost(&f.session, nullptr, 2, 16, 0, nullptr, 0, nullptr, 0, nullptr, GameHost);
  }
  SUBCASE("silent") {
    f.Arm();
    f.bridge.OnFrame(1s);
    f.bridge.OnFrame(6s);
    CHECK(f.log.back() == "session expired stage=armed");
  }
  CHECK(f.bridge.Session() == nullptr);
  CHECK_FALSE(f.DoCmd(f.request));
}

TEST_CASE("a stop fails the waiting request in the next frame, and permits no new attempt") {
  Fixture f;
  f.decision.reset();
  f.Arm();
  CHECK(f.DoCmd(f.request));
  f.bridge.BeginStop();
  CHECK(f.bridge.Current() == Stage::Hosting);
  f.bridge.OnFrame(1s);
  CHECK(f.request.State() == kFailed);
  CHECK(f.log.back() == "session request=host result=stopped");
  f.bridge.Arm();
  CHECK(f.bridge.Current() == Stage::Idle);
}
