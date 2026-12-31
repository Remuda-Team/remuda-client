#pragma once

#include <windows.h>

#include <cstdint>
#include <span>
#include <string_view>

#include "client/log.h"

namespace remuda {

// Notes in the log how the game ended, for finding faults. It only looks: every exception goes on
// to the game's own handlers, unchanged.

// Text on the stack, because memory may not be usable during a crash.
struct FaultText {
  char buffer[480] = {};
  size_t size = 0;
  std::string_view Text() const { return {buffer, size}; }
};
// The kind of the exception and its place. `image` is the game's program in memory.
FaultText FormatFault(const EXCEPTION_RECORD& record, std::span<const uint8_t> image);

// The numbers the processor was working with.
FaultText FormatRegisters(const CONTEXT& context);
// The functions that were running, the innermost first.
constexpr size_t kMaxCalls = 20;
FaultText FormatCalls(std::span<const uint64_t> calls, std::span<const uint8_t> image);

// The 64 bytes before and after the place a register points to, for finding out whose memory was
// damaged. Empty if it points into the game's program, or nowhere.
FaultText FormatMemory(std::string_view name, uint64_t place, std::span<const uint8_t> image);

// Logs the first few exceptions that usually mean a crash. `log` must stay open until
// StopWatchingFaults. One line each: what happened, and where. With `details`, the log also gets the
// registers, the calls, and pieces of the game's memory. Those may hold private things, so that is
// for finding a fault on your own PC, and never on by default.
void WatchFaults(const Log& log, std::span<const uint8_t> image, bool details = false);
void StopWatchingFaults();

// To be called when the game's process ends in an orderly way. Does nothing if nobody is watching.
void LogGameExit();

}  // namespace remuda
