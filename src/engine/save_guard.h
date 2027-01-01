#pragma once

#include <cstdint>
#include <functional>
#include <string_view>

namespace remuda {

// Stops each save write of the game and tells the game that the save is written.
// It stays until the game closes, so there is no function to remove it.
class SaveGuard {
 public:
  // Gets "save refused n=1" or "cloud refused n=1", on the thread of the game.
  using Report = std::function<void(std::string_view)>;

  static bool Install(void* write_save, void* cloud_save, Report report);
  static bool Installed();
  static bool Intact();
  static std::uint64_t Refused();
};

}  // namespace remuda
