#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>
#include <span>
#include <string>

#include "client/hook_sites.h"

namespace remuda {

// What the game gives a function that scripts can call.
struct NativeCall {
  void* result = nullptr;
  uint32_t count = 0;
  const uint64_t* arguments = nullptr;
  uint64_t more[32] = {};  // room for the parts we do not use
};
using NativeFn = void (*)(NativeCall* call);

struct KillFunctions {
  NativeFn playerActor;  // gives the player's character
  NativeFn kill;
  NativeFn isAlive;
};

// The three functions in the game, in the order above. Called, not hooked.
std::span<const HookSite> KillSites();

// A tool for testing what happens after a death: kills the player's own character when asked, and
// logs when it dies and is back. It is off unless the file test-kill.txt is beside the log.
class TestKill {
 public:
  using LogFn = std::function<void(const std::string&)>;

  // `asked` tells whether to kill now.
  TestKill(KillFunctions functions, std::function<bool()> asked, LogFn log)
      : functions_(functions), asked_(std::move(asked)), log_(std::move(log)) {}
  // Once per frame on the game's thread.
  void OnFrame();

 private:
  KillFunctions functions_;
  std::function<bool()> asked_;
  LogFn log_;
  int alive_ = -1;
};

}  // namespace remuda
