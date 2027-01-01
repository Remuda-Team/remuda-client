#pragma once

#include <cstdint>
#include <functional>
#include <string_view>

namespace remuda {

// Stops each save write to the disk and tells the game that the save is written.
// The multiplayer save RDR2MPSAVE.SAV goes through, because the game keeps it in memory only.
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
