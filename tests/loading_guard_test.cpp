#include "session/loading_guard.h"

#include <doctest/doctest.h>

#include <cstring>
#include <vector>

using namespace remuda;

namespace {
constexpr SessionData kData{0x00, 0x08, 0x10, 0x18, 0x20, 0x28};
struct FalseGame {
  std::vector<std::uint8_t> image = std::vector<std::uint8_t>(0x40), manager = std::vector<std::uint8_t>(0x1700);
  LoadingGuard guard{image.data(), kData};
  FalseGame() {
    Manager(manager.data());
    manager[0x1634] = 1;
  }
  void Manager(const std::uint8_t* pointer) { std::memcpy(image.data() + kData.multiplayer, &pointer, sizeof pointer); }
  void State(std::int32_t state) { std::memcpy(image.data() + kData.state, &state, sizeof state); }
};
}  // namespace

TEST_CASE("during a load, only the network update sees the multiplayer mark") {
  FalseGame game;
  struct Frame { int state, inside, after; };
  for (const Frame frame : {Frame{3, 1, 1}, {5, 1, 0}, {5, 1, 0}, {3, 1, 1}, {4, 1, 1}, {5, 1, 0}, {6, 1, 1}}) {
    CAPTURE(frame.state);
    game.State(frame.state);
    game.guard.BeforeUpdate();
    CHECK(game.manager[0x1634] == frame.inside);
    game.guard.AfterUpdate();
    CHECK(game.manager[0x1634] == frame.after);
    CHECK(game.guard.Busy() == (frame.state == 5));
  }
}

TEST_CASE("multiplayer that is off stays off") {
  FalseGame game;
  game.manager[0x1634] = 0;
  for (const int state : {3, 5, 5, 3}) {
    game.State(state);
    game.guard.BeforeUpdate();
    game.guard.AfterUpdate();
    CHECK(game.manager[0x1634] == 0);
  }
}

TEST_CASE("the guard does not write to a manager that the game replaced or removed") {
  for (const bool replaced : {true, false}) {
    FalseGame game;
    game.State(5);
    game.guard.AfterUpdate();
    REQUIRE(game.manager[0x1634] == 0);
    std::vector<std::uint8_t> other(0x1700);
    game.Manager(replaced ? other.data() : nullptr);
    game.guard.Restore();
    CHECK(game.manager[0x1634] == 0);
    CHECK(other[0x1634] == 0);
  }
}
