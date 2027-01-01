#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>

namespace remuda {

// Writes the place of a crash in the log: the kind, the address and the callers.
// It only looks. Each exception goes on to the handlers of the game, without a change.
class CrashLog {
 public:
  using Report = std::function<void(std::string_view)>;
  static constexpr int kMaxReports = 4;  // the game can handle an exception by itself, so a report is not always a crash

  static void Install(const std::uint8_t* image, std::size_t image_size, Report report);
  static void Remove();
};

}  // namespace remuda
