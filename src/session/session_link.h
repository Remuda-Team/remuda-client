#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <span>
#include <string_view>

#include "engine/hook_sites.h"
#include "session/game_memory.h"

namespace remuda {

// Connects the session code to the game.
class SessionLink {
 public:
  enum class Progress { Waiting, Ready, Failed };
  using Report = std::function<void(std::string_view)>;
  static bool Install(std::uint8_t* image, std::span<const HookSite> sites, const SessionData& data, Report report);
  static bool Intact();
  // Answers a request that waits, and then turns the hooks off. The frames must still run during this call.
  static void Remove();

  // Around the network update of the game, in each frame, on the thread of the game.
  static void BeforeUpdate(std::chrono::milliseconds now, bool world_ready);
  static void AfterUpdate();
  // Ready: the player is a member of its session.
  static Progress Current();
};

}  // namespace remuda
