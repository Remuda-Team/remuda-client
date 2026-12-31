#include "client/client.h"

#include <algorithm>
#include <atomic>
#include <format>
#include <optional>

#include "client/fault_log.h"
#include "client/game_memory.h"
#include "client/hook_set.h"
#include "client/host_trigger.h"
#include "client/loading_guard.h"
#include "client/log.h"
#include "client/packet_bridge.h"
#include "client/session_bridge.h"
#include "client/test_kill.h"

namespace remuda {
namespace {

std::atomic<uint64_t> preUpdateCalls;
std::atomic<uint64_t> sendPacketCalls;
std::atomic<uint64_t> unpackCalls;
std::atomic<uint64_t> receiveCalls;

struct Bridges {
  PacketBridge packets;
  SessionBridge session;
  HostTrigger host;
  Log& log;
  LoadingGuard loading;
  std::optional<TestKill> testKill;
};
// Null when Remuda is not running. Then every call just goes to the game.
std::atomic<Bridges*> bridges;

using PreUpdateFn = uint64_t (*)(void* self);
PreUpdateFn originalPreUpdate;
PacketBridge::SendPacketFn originalSendPacket;
PacketBridge::UnpackFn originalUnpack;
PacketBridge::ReceiveFn originalReceive;
SessionBridge::DoCmdFn originalDoCmd;
SessionBridge::SessionHostFn originalSessionHost;

uint64_t OnPreUpdate(void* self) {
  preUpdateCalls.fetch_add(1, std::memory_order_relaxed);
  if (Bridges* running = bridges) {
    running->loading.BeforeUpdate();
    running->session.OnFrame(GetTickCount64());
    if (const auto line = running->host.OnFrame()) running->log.Line(*line);
    if (running->testKill) running->testKill->OnFrame();
  }
  const uint64_t result = originalPreUpdate(self);
  if (Bridges* running = bridges) running->loading.AfterUpdate();
  return result;
}
uint64_t OnSendPacket(void* self, const GameAddress* to, const uint8_t* packet, uint32_t extra) {
  sendPacketCalls.fetch_add(1, std::memory_order_relaxed);
  Bridges* running = bridges;
  return running ? running->packets.OnSendPacket(self, to, packet, extra, originalSendPacket)
                 : originalSendPacket(self, to, packet, extra);
}
uint64_t OnUnpack(void* self, const GameAddress* from, const uint8_t* data, uint32_t length) {
  unpackCalls.fetch_add(1, std::memory_order_relaxed);
  return originalUnpack(self, from, data, length);
}
uint64_t OnReceive(void* self) {
  receiveCalls.fetch_add(1, std::memory_order_relaxed);
  Bridges* running = bridges;
  return running ? running->packets.OnReceive(self, originalReceive, OnUnpack)
                 : originalReceive(self);
}
uint64_t OnDoCmd(void* innerSession, void* request) {
  Bridges* running = bridges;
  return running ? running->session.OnDoCmd(innerSession, request, originalDoCmd)
                 : originalDoCmd(innerSession, request);
}
uint64_t OnSessionHost(void* session, void* player, int mode, int publicSlots, int privateSlots,
                       void* attributes, uint32_t flags, void* data, uint32_t size, void* status) {
  Bridges* running = bridges;
  return running ? running->session.OnSessionHost(session, player, mode, publicSlots, privateSlots,
                                                  attributes, flags, data, size, status,
                                                  originalSessionHost)
                 : originalSessionHost(session, player, mode, publicSlots, privateSlots,
                                       attributes, flags, data, size, status);
}

// F8 in the game, or the event.
bool KillAsked(HANDLE event) {
  static bool wasDown = false;
  DWORD focused = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &focused);
  const bool down = focused == GetCurrentProcessId() && (GetAsyncKeyState(VK_F8) & 0x8000) != 0;
  const bool pressed = down && !wasDown;
  wasDown = down;
  return (event && WaitForSingleObject(event, 0) == WAIT_OBJECT_0) || pressed;
}

// Turns on the test tool if its file is there.
std::optional<TestKill> MakeTestKill(const ClientConfig& config, Log& log) {
  std::error_code error;
  if (!std::filesystem::exists(config.logFile.parent_path() / "test-kill.txt", error)) return {};
  if (!MismatchedSites(config.image, KillSites()).empty()) {
    log.Line("test kill refused");
    return {};
  }
  const auto function = [&](size_t index) {
    return reinterpret_cast<NativeFn>(const_cast<uint8_t*>(config.image.data()) +
                                      KillSites()[index].rva);
  };
  log.Line("test kill on");
  return TestKill({function(0), function(1), function(2)},
                  [event = config.kill] { return KillAsked(event); },
                  [&log](const std::string& line) { log.Line(line); });
}

// How long to wait for one more frame before the hooks come out.
constexpr auto kLastFrame = std::chrono::seconds(1);
// And how long a frame that already began may take to leave our code.
constexpr DWORD kFrameEnd = 50;

// How the session we asked for is doing. -1 means it is gone or could not be read.
std::string FormatSession(const Bridges& running) {
  int state = -1;
  int members = -1;
  if (const auto session = reinterpret_cast<uint64_t>(running.session.Session())) {
    if (!SafeRead(session + kSessionInner + kInnerState, state)) state = -1;
    if (!SafeRead(session + kSessionInner + kInnerMembers, members)) members = -1;
  }
  return std::format("session state={} members={} relayed_out={} relayed_in={} stage={}", state,
                     members, running.packets.RelayedOut(), running.packets.RelayedIn(),
                     Name(running.session.CurrentStage()));
}

std::string Join(const std::vector<std::string>& names) {
  std::string text;
  for (const auto& name : names) {
    if (!text.empty()) text += ',';
    text += name;
  }
  return text;
}

template <typename Function>
Function FunctionAt(const ClientConfig& config, SiteIndex site) {
  return reinterpret_cast<Function>(const_cast<uint8_t*>(config.image.data()) +
                                    config.sites[site].rva);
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
  const auto hook = [&](SiteIndex site, auto* detour, auto*& original) {
    return HookRequest{FunctionAt<void*>(config, site), reinterpret_cast<void*>(detour),
                       reinterpret_cast<void**>(&original)};
  };
  const HookRequest requests[] = {
      hook(kPreUpdate, OnPreUpdate, originalPreUpdate),
      hook(kSendPacket, OnSendPacket, originalSendPacket),
      hook(kUnpack, OnUnpack, originalUnpack),
      hook(kReceive, OnReceive, originalReceive),
      hook(kDoCmd, OnDoCmd, originalDoCmd),
      hook(kSessionHost, OnSessionHost, originalSessionHost),
  };
  preUpdateCalls = 0;
  sendPacketCalls = 0;
  unpackCalls = 0;
  receiveCalls = 0;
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
  return std::format(
      "tick t={} pre_update={} send_packet={} unpack={} receive={} player={} relayed_out={} "
      "relayed_in={} intact={}",
      tick.seconds, tick.preUpdate, tick.sendPacket, tick.unpack, tick.receive, tick.player,
      tick.relayedOut, tick.relayedIn, tick.intact ? 1 : 0);
}

std::string FormatProbe(const Probe& probe) {
  return std::format("probe manager={} net_state={} allocator={} players={} player_index={} "
                     "multiplayer={} objects={}",
                     probe.manager, probe.netState, probe.allocator, probe.players,
                     probe.playerIndex, probe.multiplayer, probe.objects);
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
  uint64_t multiplayer = 0;
  uint8_t started = 0;
  if (ReadImagePointer(image, kMultiplayerPointer, multiplayer) && multiplayer != 0 &&
      SafeRead(multiplayer + kMultiplayerStarted, started)) {
    probe.multiplayer = started != 0;
  }
  if (ReadImagePointer(image, kMultiplayerObjects, value)) probe.objects = value != 0;
  return probe;
}

void RunClient(const ClientConfig& config) {
  using Clock = std::chrono::steady_clock;
  Log log(config.logFile);
  const auto say = [&log](const std::string& line) { log.Line(line); };
  RelayClient relay({}, say);
  Bridges running{
      .packets = PacketBridge(relay),
      .session = SessionBridge(relay, say),
      .host = HostTrigger(config.image, FunctionAt<HostTrigger::HostSessionFn>(config, kHostSession),
                          FunctionAt<HostTrigger::StartMultiplayerFn>(config, kStartMultiplayer),
                          running.session, relay, say),
      .log = log,
      .loading = LoadingGuard(config.image),
      .testKill = {}};
  HookSet hooks;
  const bool started = Start(config, hooks, log);
  if (started) {
    // Only for finding a fault on your own PC: the file must be put there by hand.
    std::error_code error;
    const auto askForDetails = config.logFile.parent_path() / "crash-details.txt";
    WatchFaults(log, config.image, std::filesystem::exists(askForDetails, error));
    running.testKill = MakeTestKill(config, log);
    bridges = &running;
    relay.Start(config.relayPort);
  }
  SetEvent(config.ready);
  if (!started) return;

  const auto begin = Clock::now();
  const auto seconds = [&] {
    return std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - begin).count();
  };
  bool intact = true;
  const auto stopHooks = [&] {
    // The game may be waiting for an answer from us, and only its next frame can give it one.
    running.session.BeginStop();
    const auto idle = [&] { return running.session.CurrentStage() == SessionBridge::Stage::Idle; };
    const auto giveUp = Clock::now() + kLastFrame;
    while (!idle() && Clock::now() < giveUp) Sleep(5);
    if (!idle()) log.Line("request left waiting");
    const bool removed = hooks.Remove();
    bridges = nullptr;
    Sleep(kFrameEnd);
    const auto loaded = Clock::now() + config.loadEnd;
    while (running.loading.Busy() && Clock::now() < loaded) Sleep(5);
    running.loading.Restore();
    relay.Stop();
    StopWatchingFaults();
    return removed;
  };
  // Something in the game undid a hook. Say so, take out the rest, and never put them back.
  const auto reportChange = [&] {
    const auto when = seconds();
    log.Line(std::format("HOOK_CHANGED t={} removed={}", when, stopHooks() ? 1 : 0));
  };

  // Waits for the next tick, and passes on requests to host. False when it is time to stop.
  const auto waitForTick = [&](Clock::time_point tick) {
    const HANDLE events[] = {config.stop, config.host};
    const DWORD count = config.host ? 2 : 1;
    for (;;) {
      const auto left = std::chrono::ceil<std::chrono::milliseconds>(tick - Clock::now()).count();
      const DWORD result = WaitForMultipleObjects(count, events, FALSE,
                                                  static_cast<DWORD>(std::max<long long>(left, 0)));
      if (result == WAIT_TIMEOUT) return true;
      if (result != WAIT_OBJECT_0 + 1) return false;
      running.host.Request();
    }
  };

  for (int count = 1; intact && waitForTick(Clock::now() + config.tickEvery); ++count) {
    intact = hooks.Intact();
    log.Line(FormatTick({.seconds = seconds(),
                         .preUpdate = preUpdateCalls,
                         .sendPacket = sendPacketCalls,
                         .unpack = unpackCalls,
                         .receive = receiveCalls,
                         .player = relay.Id(),
                         .relayedOut = running.packets.RelayedOut(),
                         .relayedIn = running.packets.RelayedIn(),
                         .intact = intact}));
    if (running.host.Asked()) log.Line(FormatSession(running));
    if (count % 6 == 0) log.Line(FormatProbe(ReadProbe(config.image)));
    if (!intact) reportChange();
  }

  WaitForSingleObject(config.stop, INFINITE);
  if (intact && !hooks.Intact()) reportChange();
  const bool removed = stopHooks();
  // A game thread may still be using the bridges, so they must outlive this wait.
  Sleep(static_cast<DWORD>(config.settle.count()));
  log.Line(std::format("stop removed={}", removed ? 1 : 0));
}

}  // namespace remuda
