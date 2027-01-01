#include "module/module.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <format>
#include <memory>

#include "engine/hook_set.h"
#include "engine/log.h"
#include "engine/save_guard.h"

namespace remuda {
namespace {
std::atomic<std::uint64_t> g_pre_update{0}, g_send_packet{0}, g_unpack{0};

std::uint64_t (*g_original_pre_update)(void*) = nullptr;
std::uint64_t (*g_original_send_packet)(void*, void*, void*, std::int32_t) = nullptr;
std::uint64_t (*g_original_unpack)(void*, void*, void*, std::uint32_t) = nullptr;

std::uint64_t PreUpdate(void* self) {
  ++g_pre_update;
  return g_original_pre_update(self);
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
bool StartHooks(const ModuleConfig& config, const std::shared_ptr<Log>& log, HookSet& counters) {
  if (!config.supported_build) {
    log->Line("refused build");
    return false;
  }
  const auto wrong = MismatchedSites({config.image, config.image_size}, config.sites);
  if (config.sites.size() != kSiteCount || !wrong.empty()) {
    std::string names;
    for (const std::string& name : wrong) names += (names.empty() ? "" : ",") + name;
    log->Line("refused sites=" + names);
    return false;
  }
  const auto at = [&](SiteIndex site) -> void* { return config.image + config.sites[site].rva; };
  // The guard keeps the log alive after the module stops.
  if (!SaveGuard::Install(at(kWriteSave), at(kCloudSave), [log](std::string_view text) { log->Line(text); })) {
    log->Line("refused hooks=save_guard");
    return false;
  }
  const std::array requests{
      HookRequest{at(kPreUpdate), reinterpret_cast<void*>(&PreUpdate), reinterpret_cast<void**>(&g_original_pre_update)},
      HookRequest{at(kSendPacket), reinterpret_cast<void*>(&SendPacket), reinterpret_cast<void**>(&g_original_send_packet)},
      HookRequest{at(kUnpack), reinterpret_cast<void*>(&Unpack), reinterpret_cast<void**>(&g_original_unpack)}};
  if (!counters.Install(requests)) {
    log->Line("refused hooks=counters saves=guarded");
    return false;
  }
  log->Line("start build=ok sites=ok");
  return true;
}
}  // namespace

std::string FormatTick(const TickInfo& tick) {
  return std::format("tick t={} pre_update={} send_packet={} unpack={} saves={} intact={}", tick.seconds, tick.pre_update,
                     tick.send_packet, tick.unpack, tick.saves, tick.intact ? 1 : 0);
}

std::wstring ReadyEventName(std::uint32_t process_id) { return std::format(L"Local\\RemudaReady-{}", process_id); }
std::wstring StopEventName(std::uint32_t process_id) { return std::format(L"Local\\RemudaStop-{}", process_id); }

std::filesystem::path LogPath(const std::filesystem::path& dll, std::uint32_t process_id) {
  return dll.parent_path() / "logs" / std::format("game-{}.log", process_id);
}

ModuleResult RunModule(const ModuleConfig& config) {
  const auto log = std::make_shared<Log>(config.log);
  // Never closed: a later launcher must see that the start is complete.
  const HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, ReadyEventName(config.process_id).c_str());
  const Event stop(StopEventName(config.process_id));
  if (!ready || !stop.handle) {
    log->Line("refused events");
    SetEvent(ready);
    return ModuleResult::Refused;
  }

  g_pre_update = g_send_packet = g_unpack = 0;
  HookSet counters;
  const bool started = StartHooks(config, log, counters);
  SetEvent(ready);
  if (!started) return ModuleResult::Refused;

  using Clock = std::chrono::steady_clock;
  const auto begin = Clock::now();
  auto result = ModuleResult::Stopped;
  while (WaitForSingleObject(stop.handle, static_cast<DWORD>(config.tick.count())) == WAIT_TIMEOUT) {
    TickInfo tick{std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - begin).count(),
                  g_pre_update, g_send_packet, g_unpack, SaveGuard::Refused(), counters.Intact() && SaveGuard::Intact()};
    log->Line(FormatTick(tick));
    if (!tick.intact) {
      // Somebody wrote over a hook. Do not write it again.
      log->Line(std::format("HOOK_CHANGED t={}", tick.seconds));
      result = ModuleResult::HookChanged;
      break;
    }
  }
  counters.Remove();
  log->Line(SaveGuard::Intact() ? "stop removed=1 saves=guarded" : "stop removed=1 saves=NOT_GUARDED");
  return result;
}

}  // namespace remuda
