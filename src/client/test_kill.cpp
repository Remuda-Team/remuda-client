#include "client/test_kill.h"

namespace remuda {

namespace {

constexpr HookSite kKillSites[] = {
    {"player_actor", 0xad7bf0,
     {0x48, 0x8b, 0x05, 0x39, 0x33, 0x80, 0x01, 0x48, 0x85, 0xc0, 0x74, 0x3e, 0x80, 0xb8, 0xe9,
      0x05}},
    {"kill_actor", 0xad2ec0,
     {0x48, 0x8b, 0xd1, 0x48, 0x8d, 0x0d, 0x06, 0xf2, 0xff, 0xff, 0xe9, 0x51, 0x6d, 0x78, 0xff,
      0xcc}},
    {"is_actor_alive", 0xad2ee0,
     {0x48, 0x8b, 0xd1, 0x48, 0x8d, 0x0d, 0xf6, 0xf1, 0xff, 0xff, 0xe9, 0xa1, 0x69, 0x78, 0xff,
      0xcc}},
};

uint32_t Call(NativeFn function, uint32_t argument) {
  uint64_t arguments[8] = {argument};
  uint64_t result[4] = {};
  NativeCall call{.result = result, .count = 1, .arguments = arguments};
  function(&call);
  return static_cast<uint32_t>(result[0]);
}

}  // namespace

std::span<const HookSite> KillSites() { return kKillSites; }

void TestKill::OnFrame() {
  const uint32_t actor = Call(functions_.playerActor, 0);
  const bool found = actor != 0 && actor != ~uint32_t{0};
  const int alive = found && static_cast<uint8_t>(Call(functions_.isAlive, actor)) != 0 ? 1 : 0;
  if (alive != alive_) log_(alive ? "player alive=1" : "player alive=0");
  alive_ = alive;
  if (!asked_()) return;
  if (!alive) {
    log_("test kill blocked=not_alive");
    return;
  }
  log_("test kill");
  Call(functions_.kill, actor);
}

}  // namespace remuda
