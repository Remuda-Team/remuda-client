#include "engine/world_start.h"

#include <doctest/doctest.h>

#include <string>

using namespace remuda;
using namespace std::chrono_literals;
using Step = WorldStart::Step;

namespace {
struct FalseGame : GameActions {
  std::string calls;
  void LoadMapGraphics() override { calls += "graphics "; }
  void StartNewWorld() override { calls += "world "; }
  void PlacePlayer() override { calls += "place "; }
  void ShowWorld() override { calls += "show "; }
};
constexpr GameView kTitle{.state = 3};
constexpr GameView kLoading{.state = 5};
constexpr GameView kAsked{.state = 5, .mission_asked = true};
constexpr GameView kInWorld{.state = 3, .mission_asked = true, .has_player = true};
constexpr GameView kPlaceLoads{.state = 5, .mission_asked = true, .has_player = true};
}  // namespace

TEST_CASE("the start goes from the title to the world in the order of the game") {
  FalseGame game;
  WorldStart start;
  CHECK(start.OnFrame(kLoading, game, 0ms) == Step::WaitTitle);
  CHECK(game.calls == "");
  CHECK(start.OnFrame(kTitle, game, 1s) == Step::WaitMission);
  CHECK(game.calls == "graphics world ");
  CHECK(start.OnFrame(kLoading, game, 2s) == Step::WaitMission);
  CHECK(start.OnFrame(kAsked, game, 3s) == Step::WaitPlayer);
  CHECK(game.calls == "graphics world ");
  CHECK(start.OnFrame(kAsked, game, 4s) == Step::WaitPlayer);
  CHECK(start.OnFrame(kInWorld, game, 5s) == Step::WaitPlace);
  CHECK(game.calls == "graphics world place ");
  // The load of the place can begin some frames later.
  CHECK(start.OnFrame(kInWorld, game, 5s + 16ms) == Step::WaitPlace);
  CHECK(start.OnFrame(kPlaceLoads, game, 6s) == Step::WaitPlace);
  CHECK(start.OnFrame(kInWorld, game, 7s) == Step::Done);
  CHECK(game.calls == "graphics world place show ");
}

TEST_CASE("a completed start does nothing more") {
  FalseGame game;
  WorldStart start;
  for (const GameView& view : {kTitle, kAsked, kInWorld}) start.OnFrame(view, game, 1s);
  start.OnFrame(kInWorld, game, 1s + WorldStart::kSettle);
  REQUIRE(start.Current() == Step::Done);
  const std::string calls = game.calls;
  for (const GameView& view : {kTitle, kLoading, GameView{.state = 4, .has_player = true}}) CHECK(start.OnFrame(view, game, 200s) == Step::Done);
  CHECK(game.calls == calls);
}

TEST_CASE("when the game loads the world again, the player gets a place and the world shows again") {
  FalseGame game;
  WorldStart start;
  for (const GameView& view : {kTitle, kAsked, kInWorld}) start.OnFrame(view, game, 1s);
  start.OnFrame(kInWorld, game, 1s + WorldStart::kSettle);
  REQUIRE(start.Current() == Step::Done);
  game.calls.clear();
  CHECK(start.OnFrame(kAsked, game, 100s) == Step::WaitPlayer);
  CHECK(start.OnFrame(kInWorld, game, 101s) == Step::WaitPlace);
  CHECK(start.OnFrame(kInWorld, game, 102s) == Step::WaitPlace);  // the settle time counts again
  CHECK(start.OnFrame(kInWorld, game, 104s) == Step::Done);
  CHECK(game.calls == "place show ");
}

TEST_CASE("the start does not begin while the title is on the screen") {
  FalseGame game;
  WorldStart start;
  CHECK(start.OnFrame({.state = 3, .title_drawn = true}, game, 1s) == Step::WaitTitle);
  CHECK(game.calls == "");
}

TEST_CASE("a step that takes too long stops the start and shows the world") {
  FalseGame game;
  WorldStart start;
  start.OnFrame(kTitle, game, 1s);
  start.OnFrame(kAsked, game, 50s);
  // The limit counts for each step, not for the full start.
  CHECK(start.OnFrame(kAsked, game, 109s) == Step::WaitPlayer);
  CHECK(start.OnFrame(kAsked, game, 111s) == Step::Failed);
  CHECK(start.FailedIn() == Step::WaitPlayer);
  CHECK(game.calls == "graphics world show ");
  CHECK(start.OnFrame(kInWorld, game, 112s) == Step::Failed);
  CHECK(game.calls == "graphics world show ");
}

TEST_CASE("a wait for the title that takes too long changes nothing in the game") {
  FalseGame game;
  WorldStart start;
  start.OnFrame(kLoading, game, 100s);  // the limit counts from the first frame
  CHECK(start.OnFrame(kLoading, game, 159s) == Step::WaitTitle);
  CHECK(start.OnFrame(kLoading, game, 161s) == Step::Failed);
  CHECK(game.calls == "");
}

TEST_CASE("the start does nothing more when the game quits") {
  FalseGame game;
  WorldStart start;
  start.OnFrame(kTitle, game, 1s);
  CHECK(start.OnFrame({.state = 6, .mission_asked = true}, game, 2s) == Step::Failed);
  CHECK(game.calls == "graphics world ");
}

TEST_CASE("each step has a name for the log") {
  CHECK(Name(Step::WaitTitle) == std::string("title"));
  CHECK(Name(Step::WaitMission) == std::string("mission"));
  CHECK(Name(Step::WaitPlayer) == std::string("player"));
  CHECK(Name(Step::WaitPlace) == std::string("place"));
  CHECK(Name(Step::Done) == std::string("done"));
  CHECK(Name(Step::Failed) == std::string("failed"));
}
