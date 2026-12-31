#include "client/client.h"

#include <atomic>
#include <format>

#include "client/hook_set.h"
#include "client/log.h"

namespace remuda {
namespace {

std::atomic<uint64_t> preUpdateCalls;
std::atomic<uint64_t> sendPacketCalls;
std::atomic<uint64_t> unpackCalls;

using PreUpdateFn = uint64_t (*)(void* self);
using SendPacketFn = uint64_t (*)(void* self, void* address, void* packet, uint32_t extra);
using UnpackFn = uint64_t (*)(void* self, void* address, void* data, uint32_t length);
PreUpdateFn originalPreUpdate;
SendPacketFn originalSendPacket;
UnpackFn originalUnpack;

uint64_t OnPreUpdate(void* self) {
  preUpdateCalls.fetch_add(1, std::memory_order_relaxed);
  return originalPreUpdate(self);
}
uint64_t OnSendPacket(void* self, void* address, void* packet, uint32_t extra) {
  sendPacketCalls.fetch_add(1, std::memory_order_relaxed);
  return originalSendPacket(self, address, packet, extra);
}
uint64_t OnUnpack(void* self, void* address, void* data, uint32_t length) {
  unpackCalls.fetch_add(1, std::memory_order_relaxed);
  return originalUnpack(self, address, data, length);
}

// Where the game keeps the objects a session will need. See note 07, section 5.
constexpr uint32_t kManagerPointer = 0x2c45620;
constexpr uint32_t kAllocatorPointer = 0x2c455d8;
constexpr uint32_t kIndexHolderPointer = 0x2c456e8;
constexpr uint32_t kManagerNetState = 0x4c;
constexpr uint32_t kManagerPlayers = 0xcf0;
constexpr uint32_t kHolderPlayerIndex = 0x2938;

// Reads through Windows, so an address that is not readable is an error and not a crash.
template <typename T>
bool SafeRead(uint64_t address, T& out) {
  SIZE_T read = 0;
  return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address), &out,
                           sizeof(T), &read) &&
         read == sizeof(T);
}

bool ReadImagePointer(std::span<const uint8_t> image, uint32_t rva, uint64_t& out) {
  if (image.size() < rva + sizeof(out)) return false;
  return SafeRead(reinterpret_cast<uint64_t>(image.data()) + rva, out);
}

std::string Join(const std::vector<std::string>& names) {
  std::string text;
  for (const auto& name : names) {
    if (!text.empty()) text += ',';
    text += name;
  }
  return text;
}

// Hooks the sites, or logs why not.
bool Start(const ClientConfig& config, HookSet& hooks, Log& log) {
  // Without a log nobody could tell what Remuda did, so it does nothing.
  if (!log.IsOpen()) return false;
  const auto bad = MismatchedSites(config.image, config.sites);
  if (!bad.empty()) {
    log.Line("refused sites=" + Join(bad));
    return false;
  }
  const auto at = [&](size_t i) {
    return const_cast<uint8_t*>(config.image.data()) + config.sites[i].rva;
  };
  const HookRequest requests[] = {
      {at(0), reinterpret_cast<void*>(OnPreUpdate), reinterpret_cast<void**>(&originalPreUpdate)},
      {at(1), reinterpret_cast<void*>(OnSendPacket), reinterpret_cast<void**>(&originalSendPacket)},
      {at(2), reinterpret_cast<void*>(OnUnpack), reinterpret_cast<void**>(&originalUnpack)},
  };
  preUpdateCalls = 0;
  sendPacketCalls = 0;
  unpackCalls = 0;
  if (!hooks.Install(requests)) {
    const int removed = hooks.Remove() ? 1 : 0;
    log.Line(std::format("refused hooks={} removed={}", hooks.Error(), removed));
    return false;
  }
  log.Line("start build_sites=ok");
  return true;
}

}  // namespace

std::string FormatTick(const Tick& tick) {
  return std::format("tick t={} pre_update={} send_packet={} unpack={} intact={}", tick.seconds,
                     tick.preUpdate, tick.sendPacket, tick.unpack, tick.intact ? 1 : 0);
}

std::string FormatProbe(const Probe& probe) {
  return std::format("probe manager={} net_state={} allocator={} players={} player_index={}",
                     probe.manager, probe.netState, probe.allocator, probe.players,
                     probe.playerIndex);
}

Probe ReadProbe(std::span<const uint8_t> image) {
  Probe probe;
  uint64_t manager = 0;
  uint64_t value = 0;
  if (ReadImagePointer(image, kManagerPointer, manager)) probe.manager = manager != 0;
  if (ReadImagePointer(image, kAllocatorPointer, value)) probe.allocator = value != 0;
  if (manager != 0) {
    int netState = 0;
    if (SafeRead(manager + kManagerNetState, netState)) probe.netState = netState;
    if (SafeRead(manager + kManagerPlayers, value)) probe.players = value != 0;
  }
  uint64_t holder = 0;
  int index = 0;
  if (ReadImagePointer(image, kIndexHolderPointer, holder) && holder != 0 &&
      SafeRead(holder + kHolderPlayerIndex, index)) {
    probe.playerIndex = index;
  }
  return probe;
}

void RunClient(const ClientConfig& config) {
  using Clock = std::chrono::steady_clock;
  Log log(config.logFile);
  HookSet hooks;
  const bool started = Start(config, hooks, log);
  SetEvent(config.ready);
  if (!started) return;

  const auto begin = Clock::now();
  const auto seconds = [&] {
    return std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - begin).count();
  };
  const auto wait = static_cast<DWORD>(config.tickEvery.count());
  bool intact = true;
  // Something in the game undid a hook. Say so, take out the rest, and never put them back.
  const auto reportChange = [&] {
    const auto when = seconds();
    log.Line(std::format("HOOK_CHANGED t={} removed={}", when, hooks.Remove() ? 1 : 0));
  };

  for (int count = 1; intact && WaitForSingleObject(config.stop, wait) == WAIT_TIMEOUT; ++count) {
    intact = hooks.Intact();
    log.Line(FormatTick({seconds(), preUpdateCalls, sendPacketCalls, unpackCalls, intact}));
    if (count % 6 == 0) log.Line(FormatProbe(ReadProbe(config.image)));
    if (!intact) reportChange();
  }

  WaitForSingleObject(config.stop, INFINITE);
  if (intact && !hooks.Intact()) reportChange();
  const bool removed = hooks.Remove();
  Sleep(static_cast<DWORD>(config.settle.count()));
  log.Line(std::format("stop removed={}", removed ? 1 : 0));
}

}  // namespace remuda
