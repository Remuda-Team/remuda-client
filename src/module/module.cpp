#include "module/module.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <format>
#include <memory>
#include <thread>

#include "engine/crash_log.h"
#include "engine/hook_set.h"
#include "engine/log.h"
#include "engine/save_guard.h"
#include "module/module_state.h"
#include "net/server_link.h"
#include "session/session_link.h"

namespace remuda {
namespace {
std::atomic<std::uint64_t> g_pre_update{0}, g_send_packet{0}, g_unpack{0};

std::atomic<bool> g_world{false};
std::chrono::steady_clock::time_point g_begin;
HANDLE g_kill = nullptr;
bool g_with_session = false;
std::atomic<ModuleState*> g_state{nullptr};
std::unique_ptr<ServerLink> g_server;  // changes only while no frame can use it
bool g_server_joined = false;

StartProblem ProblemOf(ServerLink::Status status) {
  switch (status) {
    case ServerLink::Status::Connecting:
    case ServerLink::Status::Joined: return StartProblem::None;
    case ServerLink::Status::Full: return StartProblem::ServerFull;
    case ServerLink::Status::OtherVersion: return StartProblem::ServerVersion;
    case ServerLink::Status::NameInUse: return StartProblem::ServerName;
    case ServerLink::Status::NoAnswer: return StartProblem::ServerNoAnswer;
    case ServerLink::Status::Lost: return StartProblem::ServerLost;
  }
  return StartProblem::None;
}

void Fail(StartProblem problem) {
  ModuleState* state = g_state;
  if (!state || state->stage == StartStage::InWorld || state->stage == StartStage::Failed) return;
  state->problem = problem;  // first, because the launcher reads it after the stage
  state->stage = StartStage::Failed;
}

// True when the world can start. Without an answer from the server, the game stays on its title.
bool ServerPermits() {
  if (!g_server || g_server_joined) return true;
  const ServerLink::View view = g_server->Current();
  if (view.status == ServerLink::Status::Joined) {
    const net::Place& place = view.welcome.spawn;
    GameLink::SetSpawn(place.x, place.y, place.z);
    return g_server_joined = true;
  }
  if (const StartProblem problem = ProblemOf(view.status); problem != StartProblem::None) Fail(problem);
  return false;
}

std::uint64_t (*g_original_pre_update)(void*) = nullptr;
std::uint64_t (*g_original_send_packet)(void*, void*, void*, std::int32_t) = nullptr;
std::uint64_t (*g_original_unpack)(void*, void*, void*, std::uint32_t) = nullptr;

std::uint64_t PreUpdate(void* self) {
  ++g_pre_update;
  if (!g_world) return g_original_pre_update(self);
  const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - g_begin);
  const bool permitted = ServerPermits();
  if (permitted) GameLink::OnFrame(now);
  if (g_kill && WaitForSingleObject(g_kill, 0) == WAIT_OBJECT_0) GameLink::KillPlayer();
  SessionLink::BeforeUpdate(now, GameLink::WorldReady());
  const std::uint64_t result = g_original_pre_update(self);
  SessionLink::AfterUpdate();
  if (ModuleState* state = g_state) {
    const auto session = g_with_session ? SessionLink::Current() : SessionLink::Progress::Ready;
    const StartStage next = NextStage(state->stage, GameLink::Step(), g_with_session, session);
    if (next == StartStage::Failed) {
      Fail(StartProblem::World);
    } else {
      state->stage = next;
    }
    if (g_server) g_server->SetInWorld(next == StartStage::InWorld && GameLink::WorldReady());
  }
  return result;
}
std::uint64_t SendPacket(void* self, void* address, void* packet, std::int32_t extra) {
  ++g_send_packet;
  return g_original_send_packet(self, address, packet, extra);
}
std::uint64_t Unpack(void* self, void* address, void* data, std::uint32_t length) {
  ++g_unpack;
  return g_original_unpack(self, address, data, length);
}

struct Event {
  HANDLE handle;
  explicit Event(const std::wstring& name) : handle(CreateEventW(nullptr, TRUE, FALSE, name.c_str())) {}
  ~Event() {
    if (handle) CloseHandle(handle);
  }
  Event(const Event&) = delete;
  Event& operator=(const Event&) = delete;
};

// Checks everything first, and then installs the save guard before the counters.
ModuleStatus StartHooks(const ModuleConfig& config, const std::shared_ptr<Log>& log, HookSet& counters) {
  if (!config.supported_build) {
    log->Line("refused build");
    return ModuleStatus::RefusedBuild;
  }
  const auto wrong = MismatchedSites({config.image, config.image_size}, config.sites);
  if (config.sites.size() != kSiteCount || !wrong.empty()) {
    std::string names;
    for (const std::string& name : wrong) names += (names.empty() ? "" : ",") + name;
    log->Line("refused sites=" + names);
    return ModuleStatus::Refused;
  }
  const auto at = [&](SiteIndex site) -> void* { return config.image + config.sites[site].rva; };
  // The guard keeps the log alive after the module stops.
  if (!SaveGuard::Install(at(kWriteSave), at(kCloudSave), [log](std::string_view text) { log->Line(text); })) {
    log->Line("refused hooks=save_guard");
    return ModuleStatus::Refused;
  }
  const std::array requests{
      HookRequest{at(kPreUpdate), reinterpret_cast<void*>(&PreUpdate), reinterpret_cast<void**>(&g_original_pre_update)},
      HookRequest{at(kSendPacket), reinterpret_cast<void*>(&SendPacket), reinterpret_cast<void**>(&g_original_send_packet)},
      HookRequest{at(kUnpack), reinterpret_cast<void*>(&Unpack), reinterpret_cast<void**>(&g_original_unpack)}};
  if (!counters.Install(requests)) {
    log->Line("refused hooks=counters saves=guarded");
    return ModuleStatus::Refused;
  }
  if (config.world && !GameLink::Install(config.image, config.sites, *config.world, [log](std::string_view text) { log->Line(text); })) {
    counters.Remove();
    log->Line("refused hooks=world saves=guarded");
    return ModuleStatus::Refused;
  }
  if (config.world && config.session &&
      !SessionLink::Install(config.image, config.sites, *config.session, [log](std::string_view text) { log->Line(text); })) {
    GameLink::Remove();
    counters.Remove();
    log->Line("refused hooks=session saves=guarded");
    return ModuleStatus::Refused;
  }
  g_kill = config.test_kill ? CreateEventW(nullptr, FALSE, FALSE, KillEventName(config.process_id).c_str()) : nullptr;
  log->Line(std::format("start build=ok sites=ok{}{}", config.world ? " world=1" : "", config.world && config.session ? " session=1" : ""));
  // For the tests of the direct start. The log stays on this computer.
  if (config.world) CrashLog::Install(config.image, config.image_size, [log](std::string_view text) { log->Line(text); });
  g_with_session = config.session != nullptr;
  g_server_joined = false;
  if (config.world && !config.server.empty()) {
    g_server = std::make_unique<ServerLink>(config.server, config.player_name, [log](std::string_view text) { log->Line(text); });
  }
  g_world = config.world != nullptr;
  return ModuleStatus::Running;
}
}  // namespace

std::string FormatTick(const TickInfo& tick) {
  return std::format("tick t={} pre_update={} send_packet={} unpack={} saves={} intact={}", tick.seconds, tick.pre_update,
                     tick.send_packet, tick.unpack, tick.saves, tick.intact ? 1 : 0);
}

std::wstring ReadyEventName(std::uint32_t process_id) { return std::format(L"Local\\RemudaReady-{}", process_id); }
std::wstring StopEventName(std::uint32_t process_id) { return std::format(L"Local\\RemudaStop-{}", process_id); }

StartStage NextStage(StartStage now, WorldStart::Step world, bool with_session, SessionLink::Progress session) {
  if (now == StartStage::InWorld || now == StartStage::Failed) return now;
  switch (world) {
    case WorldStart::Step::WaitTitle: return StartStage::Intro;
    case WorldStart::Step::Failed: return StartStage::Failed;
    case WorldStart::Step::Done: break;
    default: return StartStage::World;
  }
  if (!with_session || session == SessionLink::Progress::Ready) return StartStage::InWorld;
  return session == SessionLink::Progress::Failed ? StartStage::Failed : StartStage::Session;
}

std::wstring KillEventName(std::uint32_t process_id) { return std::format(L"Local\\RemudaKill-{}", process_id); }

std::filesystem::path LogPath(const std::filesystem::path& dll, std::uint32_t process_id) {
  return dll.parent_path() / "logs" / std::format("game-{}.log", process_id);
}

ModuleResult RunModule(const ModuleConfig& config) {
  // Never closed: a later launcher must see that the start is complete.
  const HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, ReadyEventName(config.process_id).c_str());
  ModuleState* state = CreateModuleState(config.process_id);
  if (state) {
    state->stage = StartStage::None;
    state->problem = StartProblem::None;
  }
  g_state = state;
  const Event stop(StopEventName(config.process_id));
  const auto log = std::make_shared<Log>(config.log);

  g_pre_update = g_send_packet = g_unpack = 0;
  g_world = false;
  g_begin = std::chrono::steady_clock::now();
  HookSet counters;
  ModuleStatus status = ModuleStatus::Refused;
  // Without a way to report, install nothing.
  if (ready && state && stop.handle && log->IsOpen()) status = StartHooks(config, log, counters);
  if (state) {
    state->saves_guarded = SaveGuard::Intact() ? 1 : 0;
    state->status = status;
  }
  if (ready) SetEvent(ready);
  if (status != ModuleStatus::Running) return ModuleResult::Refused;

  using Clock = std::chrono::steady_clock;
  const auto begin = Clock::now();
  auto next_tick = begin + config.tick;
  auto result = ModuleResult::Stopped;
  while (WaitForSingleObject(stop.handle, static_cast<DWORD>(config.guard_check.count())) == WAIT_TIMEOUT) {
    const auto now = Clock::now();
    const bool intact = counters.Intact() && SaveGuard::Intact() && (!config.world || GameLink::Intact()) &&
                        (!config.world || !config.session || SessionLink::Intact());
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(now - begin).count();
    if (now >= next_tick || !intact) {
      log->Line(FormatTick({seconds, g_pre_update, g_send_packet, g_unpack, SaveGuard::Refused(), intact}));
      next_tick = now + config.tick;
    }
    if (!intact) {
      // Somebody wrote over a hook. Do not write it again.
      log->Line(std::format("HOOK_CHANGED t={}", seconds));
      result = ModuleResult::HookChanged;
      break;
    }
  }
  SessionLink::Remove();  // first, because it needs the frames
  counters.Remove();
  g_world = false;
  GameLink::Remove();
  // A frame that began before the stop can still use the connection. It needs much less than this time.
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  g_server.reset();
  CrashLog::Remove();
  const bool guarded = SaveGuard::Intact();
  log->Line(guarded ? "stop removed=1 saves=guarded" : "stop removed=1 saves=NOT_GUARDED");
  state->saves_guarded = guarded ? 1 : 0;
  state->status = result == ModuleResult::Stopped ? ModuleStatus::Stopped : ModuleStatus::HookChanged;
  return result;
}

void WatchSaveGuard(const ModuleConfig& config, const std::function<void()>& guard_lost) {
  if (!SaveGuard::Installed()) return;
  while (SaveGuard::Intact()) std::this_thread::sleep_for(config.guard_check);
  if (ModuleState* state = CreateModuleState(config.process_id)) state->saves_guarded = 0;
  guard_lost();
}

}  // namespace remuda
