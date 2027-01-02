#pragma once

#include <chrono>

namespace remuda {

// What the game shows in one frame.
struct GameView {
  int state = 0;               // 3 playing, 4 paused, 5 loading, 6 quitting
  bool title_drawn = false;    // the title or its menu is on the screen
  bool mission_asked = false;  // the game asked for its first mission since the last step
  bool has_player = false;
};

// The calls that the start makes. All of them run on the thread of the game.
class GameActions {
 public:
  virtual ~GameActions() = default;
  virtual void LoadMapGraphics() = 0;
  virtual void StartNewWorld() = 0;
  virtual void PlacePlayer() = 0;
  virtual void ShowWorld() = 0;
};

// Brings the game from its title to the open world, without its menus. It does each step one time for each load of the world.
class WorldStart {
 public:
  enum class Step { WaitTitle, WaitMission, WaitPlayer, WaitPlace, Done, Failed };
  using Duration = std::chrono::milliseconds;
  static constexpr Duration kLimit{60'000};  // for each step

  static constexpr Duration kSettle{2'000};  // after the player moves, the load of the place can begin some frames later

  // Call it in each frame, with the time since the start of the module.
  Step OnFrame(const GameView& view, GameActions& game, Duration now);
  Step Current() const { return step_; }
  Step FailedIn() const { return failed_in_; }  // the step that took too long, if Current() is Failed

 private:
  void Go(Step step, Duration now);

  Step step_ = Step::WaitTitle;
  Step failed_in_ = Step::Done;
  Duration entered_{0};
  bool started_ = false;
  bool place_loaded_ = false;  // the game went to the loading state after the player moved
};

const char* Name(WorldStart::Step step);

}  // namespace remuda
