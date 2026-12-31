#include "client/loading_guard.h"

#include <doctest/doctest.h>

#include <cstring>
#include <vector>

using namespace remuda;

namespace {

struct Game {
  std::vector<uint8_t> image = std::vector<uint8_t>(0x2c83000);
  std::vector<uint8_t> multiplayer = std::vector<uint8_t>(0x1700);
  Game() {
    const uint8_t* const at = multiplayer.data();
    std::memcpy(image.data() + 0x2c456b8, &at, sizeof(at));
    multiplayer[0x1634] = 1;
  }
  void State(int state) { std::memcpy(image.data() + 0x22d9bd0, &state, sizeof(state)); }
  int On() const { return multiplayer[0x1634]; }
};

}  // namespace

TEST_CASE("while the game loads, only the network update sees that multiplayer is on") {
  Game game;
  LoadingGuard guard(game.image);
  const auto frame = [&](int state, int inside, int after) {
    game.State(state);
    guard.BeforeUpdate();
    CHECK(game.On() == inside);
    guard.AfterUpdate();
    CHECK(game.On() == after);
  };
  frame(3, 1, 1);  // playing
  frame(5, 1, 0);  // loading
  frame(5, 1, 0);
  frame(3, 1, 1);
  frame(4, 1, 1);  // paused
  frame(5, 1, 0);
  frame(6, 1, 1);  // quitting: the game must see that there is something to stop
}

TEST_CASE("multiplayer that is off stays off") {
  Game game;
  game.multiplayer[0x1634] = 0;
  LoadingGuard guard(game.image);
  for (const int state : {3, 5, 5, 3}) {
    game.State(state);
    guard.BeforeUpdate();
    CHECK(game.On() == 0);
    guard.AfterUpdate();
    CHECK(game.On() == 0);
  }
}

TEST_CASE("a game without a multiplayer system, or one too small, is left alone") {
  Game game;
  game.State(5);
  std::memset(game.image.data() + 0x2c456b8, 0, 8);
  LoadingGuard guard(game.image);
  guard.AfterUpdate();
  guard.BeforeUpdate();
  LoadingGuard small(std::span<const uint8_t>(game.image).first(0x100));
  small.AfterUpdate();
  small.BeforeUpdate();
  CHECK(game.On() == 1);
}

TEST_CASE("a multiplayer system the game replaced or dropped is not written to") {
  for (const bool replaced : {true, false}) {
    Game game;
    game.State(5);
    LoadingGuard guard(game.image);
    guard.AfterUpdate();
    REQUIRE(game.On() == 0);
    std::vector<uint8_t> other(0x1700);
    const uint8_t* const now = replaced ? other.data() : nullptr;
    std::memcpy(game.image.data() + 0x2c456b8, &now, sizeof(now));
    guard.Restore();
    CHECK(game.On() == 0);
    CHECK(other[0x1634] == 0);
  }
}

TEST_CASE("the guard is busy only while it hides something from a loading game") {
  Game game;
  LoadingGuard guard(game.image);
  game.State(5);
  CHECK_FALSE(guard.Busy());
  guard.AfterUpdate();
  CHECK(guard.Busy());
  game.State(3);
  CHECK_FALSE(guard.Busy());
}
