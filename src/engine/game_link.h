#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string_view>

#include "engine/hook_sites.h"
#include "engine/world_start.h"

namespace remuda {

// Where the game keeps the values that the direct start reads. All of them are offsets from the start of the game.
struct GameData {
  std::uint32_t state;   // int: 3 playing, 4 paused, 5 loading, 6 quitting
  std::uint32_t title;   // pointer to an object. Its byte +0x34 is 1 while the start screens show
  std::uint32_t menu;    // pointer to an object. Its byte +0x3c0 is 1 while a start menu shows
  std::uint32_t saves;   // pointer to the save manager. Its byte +0x292c is 1 when the game must not save
  std::uint32_t hud;     // pointer to the object that holds the map graphics
};
const GameData& RealGameData();

// Connects the direct start to the game: reads the game in each frame, and answers its script and save requests.
class GameLink {
 public:
  using Report = std::function<void(std::string_view)>;

  static bool Install(std::uint8_t* image, std::span<const HookSite> sites, const GameData& data, Report report);
  static bool Intact();
  // Turns the hooks off. The game then starts its scripts as it does without Remuda.
  static void Remove();

  // Call it on the thread of the game, one time in each frame.
  static void OnFrame(std::chrono::milliseconds now);
  static WorldStart::Step Step();
  // Where the player stands after the start and after a death. Call it on the thread of the game.
  static void SetSpawn(float x, float y, float z);
  // True after the world shows, until the game loads it again.
  static bool WorldReady();
  // For tests. Call it on the thread of the game.
  static void KillPlayer();
};

}  // namespace remuda
