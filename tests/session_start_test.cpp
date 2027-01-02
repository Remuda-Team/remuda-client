#include "session/session_start.h"

#include <doctest/doctest.h>

#include <cstring>
#include <vector>

using namespace remuda;
using namespace std::chrono_literals;
using Step = SessionStart::Step;

namespace {
constexpr SessionData kData{0x00, 0x08, 0x10, 0x18, 0x20, 0x28};
using Bytes = std::vector<std::uint8_t>;
template <typename T>
void Put(Bytes& bytes, std::size_t at, T value) {
  std::memcpy(bytes.data() + at, &value, sizeof value);
}

// A game that is ready for a session, with multiplayer off.
struct FalseGame {
  Bytes image = Bytes(0x40), network = Bytes(0xd00), holder = Bytes(0x2940), players = Bytes(0x7a0), places = Bytes(2 * 0x3350), manager = Bytes(0x1700);
  std::string calls;
  std::vector<std::string> log;
  void* hosted_by = nullptr;
  bool host_result = true;
  SessionStart start{image.data(), kData,
                     {[this](void* m) {
                        calls += "multiplayer ";
                        CHECK(m == manager.data());
                        On();
                      },
                      [this](void* player) {
                        calls += "host ";
                        hosted_by = player;
                        return host_result;
                      }},
                     [this](std::string_view line) { log.emplace_back(line); }};
  FalseGame() {
    Put(image, kData.network, network.data());
    Put(image, kData.allocator, network.data());
    Put(image, kData.player_index, holder.data());
    Put(image, kData.multiplayer, manager.data());
    Put(network, 0x4c, 1);
    Put(network, 0xcf0, players.data());
    Put(network, 0xcf8, places.data());
    Put(players, 0x20, std::uint64_t{11});
    Put(players, 0x28, std::uint64_t{12});
    Put(players, 0x30, std::uint64_t{13});
    players[0x40] = 1;
  }
  void On() {
    manager[0x1634] = 1;
    Put(image, kData.objects, manager.data());
  }
  SessionBlock Check() const { return CheckSession(image.data(), kData); }
};
}  // namespace

TEST_CASE("the start turns multiplayer on, and hosts one session in the next frame") {
  FalseGame game;
  CHECK(game.start.OnFrame(1s) == Step::Waiting);
  CHECK(game.calls == "multiplayer ");
  CHECK(game.start.OnFrame(2s) == Step::Asked);
  CHECK(game.calls == "multiplayer host ");
  CHECK(game.hosted_by == game.players.data());
  CHECK(game.start.OnFrame(3s) == Step::Asked);
  CHECK(game.calls == "multiplayer host ");
}

TEST_CASE("the start reports that the game refused to host, and does not ask again") {
  FalseGame game;
  game.On();
  game.host_result = false;
  CHECK(game.start.OnFrame(1s) == Step::Failed);
  CHECK(game.start.OnFrame(2s) == Step::Failed);
  CHECK(game.calls == "host ");
}

TEST_CASE("each missing part has its own reason") {
  FalseGame game;
  CHECK(game.Check() == SessionBlock::NoMultiplayer);
  game.On();
  CHECK(game.Check() == SessionBlock::None);
  SUBCASE("player without numbers") {
    Put(game.players, 0x30, std::uint64_t{0});
    CHECK(game.Check() == SessionBlock::NoPlayer);
    game.players[0x40] = 4;
    Put(game.players, 0x38, std::uint32_t{5});
    CHECK(game.Check() == SessionBlock::None);
  }
  SUBCASE("player with an empty id") {
    Put(game.players, 0x28, ~std::uint64_t{0});
    CHECK(game.Check() == SessionBlock::NoPlayer);
  }
  SUBCASE("second local player") {
    Put(game.players, 0x48, 1);
    CHECK(game.Check() == SessionBlock::NoPlayer);
  }
  SUBCASE("places") {
    game.places[0x8] = 1;
    CHECK(game.Check() == SessionBlock::None);
    game.places[0x3350 + 0xb] = 1;
    CHECK(game.Check() == SessionBlock::NoFreePlace);
  }
  SUBCASE("memory") {
    Put(game.image, kData.allocator, std::uint64_t{0});
    CHECK(game.Check() == SessionBlock::NoMemory);
  }
  SUBCASE("network") {
    Put(game.network, 0x4c, 0);
    CHECK(game.Check() == SessionBlock::NetworkNotReady);
    Put(game.image, kData.network, std::uint64_t{0});
    CHECK(game.Check() == SessionBlock::NoNetwork);
  }
}

TEST_CASE("a player without an identity stops the start after 30 seconds, without a call") {
  FalseGame game;
  game.players[0x40] = 0;
  CHECK(game.start.OnFrame(10s) == Step::Waiting);
  CHECK(game.start.OnFrame(40s) == Step::Waiting);
  CHECK(game.start.OnFrame(41s) == Step::Failed);
  CHECK(game.calls == "");
  CHECK(game.log.back() == "session failed blocked=no_player");
}
