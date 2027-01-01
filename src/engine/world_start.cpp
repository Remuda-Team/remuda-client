#include "engine/world_start.h"

namespace remuda {
namespace {
constexpr int kPlaying = 3, kLoading = 5, kQuitting = 6;
}

void WorldStart::Go(Step step, Duration now) {
  step_ = step;
  entered_ = now;
}

WorldStart::Step WorldStart::OnFrame(const GameView& view, GameActions& game, Duration now) {
  if (step_ == Step::Done || step_ == Step::Failed) return step_;
  if (!started_) {
    started_ = true;
    entered_ = now;
  }
  const bool quits = view.state == kQuitting;
  if (quits || now - entered_ > kLimit) {
    failed_in_ = step_;
    // After the new world begins, the screen stays black until somebody shows it.
    if (!quits && step_ != Step::WaitTitle) game.ShowWorld();
    Go(Step::Failed, now);
    return step_;
  }
  switch (step_) {
    case Step::WaitTitle:
      if (view.state != kPlaying || view.title_drawn) break;
      game.LoadMapGraphics();
      game.StartNewWorld();
      Go(Step::WaitMission, now);
      break;
    case Step::WaitMission:
      if (!view.mission_asked) break;
      game.StartTownScripts();
      Go(Step::WaitPlayer, now);
      break;
    case Step::WaitPlayer:
      if (view.state != kPlaying || !view.has_player) break;
      game.PlacePlayer();
      Go(Step::WaitPlace, now);
      break;
    case Step::WaitPlace:
      if (view.state == kLoading) place_loaded_ = true;
      if (view.state != kPlaying || !view.has_player) break;
      if (!place_loaded_ && now - entered_ < kSettle) break;
      game.ShowWorld();
      Go(Step::Done, now);
      break;
    case Step::Done:
    case Step::Failed:
      break;
  }
  return step_;
}

const char* Name(WorldStart::Step step) {
  switch (step) {
    case WorldStart::Step::WaitTitle: return "title";
    case WorldStart::Step::WaitMission: return "mission";
    case WorldStart::Step::WaitPlayer: return "player";
    case WorldStart::Step::WaitPlace: return "place";
    case WorldStart::Step::Done: return "done";
    case WorldStart::Step::Failed: return "failed";
  }
  return "unknown";
}

}  // namespace remuda
