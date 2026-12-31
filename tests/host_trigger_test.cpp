#include "client/host_trigger.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>
#include <functional>

#include "local_server.h"
#include "support.h"

using namespace remuda;
using namespace std::chrono_literals;

namespace {

int player;
const GameView kReady{true, true, true, &player, true, &player, true, true};

struct HostCall {
  void* player;
  int slot;
  bool attributesAreEmpty;
  int totalSlots;
  int privateSlots;
  bool lan;
  bool flag;
  bool operator==(const HostCall&) const = default;
};
std::vector<HostCall> hostCalls;
uint64_t hostResult;
uint64_t GameHostSession(void* who, const int8_t* slot, const void* attributes, int totalSlots,
                         int privateSlots, bool lan, bool flag) {
  const auto* bytes = static_cast<const uint8_t*>(attributes);
  // Empty, the way the game itself writes it. All zeros is not empty: the game refuses that, does
  // not notice, and crashes a moment later.
  const bool empty = std::all_of(bytes, bytes + 8, [](uint8_t b) { return b == 0xff; }) &&
                     std::all_of(bytes + 8, bytes + 80, [](uint8_t b) { return b == 0; });
  hostCalls.push_back({who, *slot, empty, totalSlots, privateSlots, lan, flag});
  return hostResult;
}
// Stands in for the game's own start of its multiplayer system.
std::vector<void*> startCalls;
std::function<void()> onStart;
void GameStartMultiplayer(void* manager) {
  startCalls.push_back(manager);
  if (onStart) onStart();
}
uint64_t GameSessionHost(void*, void*, int mode, int, int, void*, uint32_t, void*, uint32_t, void*) {
  return mode == 0 ? 1 : 0;
}

// The parts of the game's memory that hosting looks at.
struct GameMemory {
  std::vector<uint8_t> image = std::vector<uint8_t>(0x2c83000);
  std::vector<uint8_t> manager = std::vector<uint8_t>(0xd00);
  std::vector<uint8_t> holder = std::vector<uint8_t>(0x2940);
  std::vector<uint8_t> players = std::vector<uint8_t>(0x7a0 * 2);
  std::vector<uint8_t> sessions = std::vector<uint8_t>(0x3350 * 2);
  std::vector<uint8_t> multiplayer = std::vector<uint8_t>(0x1700);

  GameMemory() {
    Put(image, 0x2c45620, manager.data());
    Put(image, 0x2c455d8, uint64_t{1});
    Put(image, 0x2c456e8, holder.data());
    Put(manager, 0x4c, 1);
    Put(manager, 0xcf0, players.data());
    Put(manager, 0xcf8, sessions.data());
    Put(holder, 0x2938, 1);  // the second player in the list is in use
    Put(image, 0x2c456b8, multiplayer.data());
    SetMultiplayer(true, true);
    SetIdentity(1, 5, 0);
  }
  template <typename T>
  static void Put(std::vector<uint8_t>& block, size_t at, T value) {
    std::memcpy(block.data() + at, &value, sizeof(value));
  }
  void SetMultiplayer(bool started, bool objects) {
    Put(multiplayer, 0x1634, uint8_t{started});
    Put(image, 0x2c82688, uint64_t{objects});
  }
  // The player's kind of account, and the two places its number can be in.
  void SetIdentity(uint8_t type, uint64_t longNumber, uint32_t shortNumber) {
    Put(players, 0x7a0 + 0x40, type);
    Put(players, 0x7a0 + 0x30, longNumber);
    Put(players, 0x7a0 + 0x38, shortNumber);
  }
  void* Player() { return players.data() + 0x7a0; }
};

struct Fixture {
  LocalServer server;
  RelayClient relay{{20ms, 50ms, 60s}};
  SessionBridge bridge{relay};
  GameMemory game;
  HostTrigger trigger{game.image, GameHostSession, GameStartMultiplayer, bridge, relay};
  Fixture() {
    hostCalls.clear();
    startCalls.clear();
    onStart = nullptr;
    hostResult = 0x101;
    relay.Start(server.Port());
    REQUIRE(Eventually([&] { return relay.Connected(); }));
  }
  bool SessionHost() {
    return bridge.OnSessionHost(&game, nullptr, 2, 16, 0, nullptr, 0, nullptr, 0, nullptr,
                                GameSessionHost) == 1;
  }
};
}  // namespace

TEST_CASE("each missing thing blocks hosting by its own name") {
  CHECK(CheckReady(kReady, true) == HostBlock::None);
  const auto without = [](auto change) {
    GameView view = kReady;
    change(view);
    return CheckReady(view, true);
  };
  CHECK(without([](GameView& v) { v.manager = false; }) == HostBlock::NoManager);
  CHECK(without([](GameView& v) { v.networkRunning = false; }) == HostBlock::NetworkNotRunning);
  CHECK(without([](GameView& v) { v.allocator = false; }) == HostBlock::NoAllocator);
  CHECK(without([](GameView& v) { v.player = nullptr; }) == HostBlock::NoPlayer);
  CHECK(without([](GameView& v) { v.sessionFree = false; }) == HostBlock::SessionBusy);
  CHECK(without([](GameView& v) { v.multiplayerStarted = false; }) == HostBlock::NoMultiplayer);
  CHECK(without([](GameView& v) { v.multiplayerObjects = false; }) == HostBlock::NoMultiplayer);
  CHECK(CheckReady(kReady, false) == HostBlock::NoRelay);
  // Multiplayer is only started when nothing else is in the way.
  GameView notStarted = kReady;
  notStarted.multiplayerStarted = false;
  CHECK(CheckReady(notStarted, false) == HostBlock::NoRelay);
}

TEST_CASE("the game's memory is read correctly") {
  GameMemory game;
  const auto check = [&](bool manager, bool running, bool allocator, void* who, bool free) {
    const GameView view = ReadGameView(game.image);
    CHECK(view.manager == manager);
    CHECK(view.networkRunning == running);
    CHECK(view.allocator == allocator);
    CHECK(view.player == who);
    CHECK(view.sessionFree == free);
  };
  check(true, true, true, game.Player(), true);

  // One of the two sessions may be in use, in either of the two ways the game marks it.
  GameMemory::Put(game.sessions, 0x8, uint8_t{1});
  check(true, true, true, game.Player(), true);
  GameMemory::Put(game.sessions, 0x3350 + 0xb, uint8_t{1});
  check(true, true, true, game.Player(), false);

  GameMemory::Put(game.players, 0x7a0 + 0x48, 1);  // not the first local player
  GameMemory::Put(game.manager, 0x4c, 0);
  GameMemory::Put(game.image, 0x2c455d8, uint64_t{0});
  check(true, false, false, nullptr, false);

  GameMemory::Put(game.players, 0x7a0 + 0x48, 0);
  GameMemory::Put(game.holder, 0x2938, -1);
  check(true, false, false, nullptr, false);

  GameMemory::Put(game.image, 0x2c45620, uint64_t{0});
  check(false, false, false, nullptr, false);
  CHECK_FALSE(ReadGameView({}).manager);
}

TEST_CASE("a player the game would refuse counts as no player") {
  GameMemory game;
  const auto found = [&] { return ReadGameView(game.image).player == game.Player(); };
  CHECK(found());
  game.SetIdentity(1, 0, 5);
  CHECK_FALSE(found());
  game.SetIdentity(4, 0, 5);
  CHECK(found());
  game.SetIdentity(4, 5, 0);
  CHECK_FALSE(found());
  for (const uint8_t type : {uint8_t{0}, uint8_t{2}, uint8_t{3}, uint8_t{5}, uint8_t{255}}) {
    game.SetIdentity(type, 5, 5);
    CHECK_FALSE(found());
  }
  game.SetIdentity(1, 5, 0);
  for (const size_t number : {size_t{0x20}, size_t{0x28}}) {
    GameMemory::Put(game.players, 0x7a0 + number, ~uint64_t{0});
    CHECK_FALSE(found());
    GameMemory::Put(game.players, 0x7a0 + number, uint64_t{7});
    CHECK(found());
  }
}

TEST_CASE("the state of the game's multiplayer system is read correctly") {
  GameMemory game;
  const auto check = [&](void* manager, bool started, bool objects) {
    const GameView view = ReadGameView(game.image);
    CHECK(view.multiplayerManager == manager);
    CHECK(view.multiplayerStarted == started);
    CHECK(view.multiplayerObjects == objects);
  };
  check(game.multiplayer.data(), true, true);
  game.SetMultiplayer(true, false);
  check(game.multiplayer.data(), true, false);
  game.SetMultiplayer(false, true);
  check(game.multiplayer.data(), false, true);
  GameMemory::Put(game.image, 0x2c456b8, uint64_t{0});
  check(nullptr, false, true);
}

TEST_CASE("the first request starts multiplayer and the next one hosts") {
  Fixture f;
  f.game.SetMultiplayer(false, false);
  onStart = [&] { f.game.SetMultiplayer(true, true); };
  f.trigger.Request();
  CHECK(f.trigger.OnFrame() == "multiplayer started=1");
  CHECK(startCalls == std::vector<void*>{f.game.multiplayer.data()});
  CHECK(hostCalls.empty());
  CHECK_FALSE(f.trigger.Asked());
  CHECK_FALSE(f.trigger.OnFrame().has_value());
  CHECK_FALSE(f.SessionHost());  // the bridge is not armed yet

  f.trigger.Request();
  CHECK(f.trigger.OnFrame() == "host asked result=1");
  CHECK(startCalls.size() == 1);
  CHECK(hostCalls.size() == 1);
}

TEST_CASE("without the objects multiplayer creates, the game is never asked to host") {
  Fixture f;
  f.game.SetMultiplayer(false, false);
  f.trigger.Request();
  CHECK(f.trigger.OnFrame() == "multiplayer started=0");  // it did nothing
  onStart = [&] { f.game.SetMultiplayer(true, false); };
  f.trigger.Request();
  CHECK(f.trigger.OnFrame() == "multiplayer started=0");
  // The game says it runs, so it is not started again.
  f.trigger.Request();
  CHECK(f.trigger.OnFrame() == "host blocked=no_multiplayer");
  CHECK(startCalls.size() == 2);

  GameMemory::Put(f.game.image, 0x2c456b8, uint64_t{0});
  f.trigger.Request();
  CHECK(f.trigger.OnFrame() == "host blocked=no_multiplayer");
  CHECK(startCalls.size() == 2);
  CHECK(hostCalls.empty());
}

TEST_CASE("a request calls the game once, with the arguments for a session of 16") {
  Fixture f;
  CHECK_FALSE(f.trigger.OnFrame().has_value());
  CHECK_FALSE(f.trigger.Asked());
  f.trigger.Request();
  CHECK(f.trigger.OnFrame() == "host asked result=1");
  CHECK_FALSE(f.trigger.OnFrame().has_value());
  CHECK(hostCalls == std::vector<HostCall>{{f.game.Player(), 0, true, 16, 0, true, false}});
  CHECK(f.trigger.Asked());
  // The bridge is armed for exactly this attempt.
  CHECK(f.SessionHost());
}

TEST_CASE("when the game refuses, the bridge is not left armed and a new attempt is possible") {
  Fixture f;
  hostResult = 0x100;
  f.trigger.Request();
  CHECK(f.trigger.OnFrame() == "host asked result=0");
  CHECK_FALSE(f.SessionHost());
  f.trigger.Request();
  CHECK(f.trigger.OnFrame() == "host asked result=0");
}

TEST_CASE("a blocked request does not reach the game") {
  Fixture f;
  GameMemory::Put(f.game.manager, 0x4c, 0);
  f.trigger.Request();
  CHECK(f.trigger.OnFrame() == "host blocked=network_not_running");
  GameMemory::Put(f.game.manager, 0x4c, 1);
  // It was one attempt. It does not wait for better times.
  CHECK_FALSE(f.trigger.OnFrame().has_value());
  f.server.Stop();
  f.relay.Stop();
  f.trigger.Request();
  CHECK(f.trigger.OnFrame() == "host blocked=no_relay");
  CHECK(hostCalls.empty());
  CHECK_FALSE(f.SessionHost());
}

TEST_CASE("a second request while hosting is blocked") {
  Fixture f;
  f.trigger.Request();
  CHECK(f.trigger.OnFrame() == "host asked result=1");
  f.trigger.Request();
  CHECK(f.trigger.OnFrame() == "host blocked=session_busy");
  CHECK(f.SessionHost());
  f.trigger.Request();
  CHECK(f.trigger.OnFrame() == "host blocked=session_busy");
  CHECK(hostCalls.size() == 1);
}
