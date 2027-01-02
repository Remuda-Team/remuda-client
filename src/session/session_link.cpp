#include "session/session_link.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <format>
#include <thread>

#include "engine/hook_set.h"
#include "session/loading_guard.h"
#include "session/session_bridge.h"
#include "session/session_start.h"

namespace remuda {
namespace {
constexpr int kSlots = 16;
// What a session is about. -1 and -1 is the game's own way to say "nothing". With zeros, the game hosts -1 places and crashes.
struct Attributes {
  std::int32_t mode = -1, type = -1;
  std::uint8_t values[72]{};
};
static_assert(sizeof(Attributes) == 80);

struct Parts {
  const std::uint8_t* image;
  SessionLink::Report report;
  LoadingGuard loading;
  SessionBridge bridge;
  SessionStart start;
  HookSet hooks;
  std::int32_t state = -1, members = -1;  // the last values in the log
};
// It is never deleted: a thread of the game can still be in a hook after the stop.
std::atomic<Parts*> g_parts{nullptr};
SessionBridge::DoCmd g_do_cmd = nullptr;
SessionBridge::Host g_host = nullptr;

std::uint64_t OnDoCmd(void* inner, void* request) {
  Parts* parts = g_parts;
  return parts ? parts->bridge.OnDoCmd(inner, request, g_do_cmd) : g_do_cmd(inner, request);
}
std::uint64_t OnHost(void* session, void* player, int mode, int public_slots, int private_slots, const void* attributes, std::uint32_t flags,
                     void* data, std::uint32_t size, void* status) {
  Parts* parts = g_parts;
  return parts ? parts->bridge.OnHost(session, player, mode, public_slots, private_slots, attributes, flags, data, size, status, g_host)
               : g_host(session, player, mode, public_slots, private_slots, attributes, flags, data, size, status);
}

void ReportState(Parts& parts) {
  const auto* session = static_cast<const std::uint8_t*>(parts.bridge.Session());
  std::int32_t state = -1, members = -1;
  if (session) {
    SafeRead(session + kSessionInner + kInnerState, state);
    SafeRead(session + kSessionInner + kInnerMembers, members);
  }
  if (state == parts.state && members == parts.members) return;
  parts.state = state;
  parts.members = members;
  parts.report(std::format("session state={} members={}", state, members));
}
}  // namespace

bool SessionLink::Install(std::uint8_t* image, std::span<const HookSite> sites, const SessionData& data, Report report) {
  if (g_parts) return false;
  const auto at = [&](SiteIndex site) -> void* { return image + sites[site].rva; };
  using StartMultiplayer = void (*)(void*);
  using HostSession = std::uint64_t (*)(void* player, const std::int8_t* slot, const void* attributes, int total, int reserved, bool local, bool flag);
  const auto start_multiplayer = reinterpret_cast<StartMultiplayer>(at(kStartMultiplayer));
  const auto host_session = reinterpret_cast<HostSession>(at(kHostSession));

  auto* parts = new Parts{
      image, report, LoadingGuard(image, data),
      // The module starts the world only after the Remuda Server accepts the player. Each player still hosts their own session.
      SessionBridge([] { return std::optional<bool>(true); }, report),
      SessionStart(image, data,
                   {[=](void* manager) { start_multiplayer(manager); },
                    [=](void* player) {
                      SessionBridge& bridge = g_parts.load()->bridge;
                      const std::int8_t slot = 0;
                      alignas(16) const Attributes attributes;
                      bridge.Arm();
                      // With local = true, the game does not ask if the player is signed in.
                      const bool asked = static_cast<std::uint8_t>(host_session(player, &slot, &attributes, kSlots, 0, true, false)) != 0;
                      if (!asked) bridge.Disarm();
                      return asked;
                    }},
                   report),
      {}};
  const std::array requests{HookRequest{at(kDoCmd), reinterpret_cast<void*>(&OnDoCmd), reinterpret_cast<void**>(&g_do_cmd)},
                            HookRequest{at(kHost), reinterpret_cast<void*>(&OnHost), reinterpret_cast<void**>(&g_host)}};
  if (!parts->hooks.Install(requests)) {
    delete parts;
    return false;
  }
  g_parts = parts;
  return true;
}

bool SessionLink::Intact() {
  Parts* parts = g_parts;
  return parts && parts->hooks.Intact();
}

void SessionLink::Remove() {
  Parts* parts = g_parts;
  if (!parts) return;
  using namespace std::chrono_literals;
  parts->bridge.BeginStop();
  for (int i = 0; i < 100 && (parts->bridge.Current() != SessionBridge::Stage::Idle || parts->loading.Busy()); ++i) std::this_thread::sleep_for(5ms);
  parts->hooks.Remove();
  g_parts = nullptr;
  // During a load, a visible mark can crash the game. Then it stays hidden.
  if (!parts->loading.Busy()) parts->loading.Restore();
}

void SessionLink::BeforeUpdate(std::chrono::milliseconds now, bool world_ready) {
  Parts* parts = g_parts;
  if (!parts) return;
  parts->loading.BeforeUpdate();
  parts->bridge.OnFrame(now);
  if (world_ready) parts->start.OnFrame(now);
  ReportState(*parts);
}

SessionLink::Progress SessionLink::Current() {
  Parts* parts = g_parts;
  if (!parts) return Progress::Failed;
  if (parts->members >= 1) return Progress::Ready;
  const SessionStart::Step step = parts->start.Current();
  const bool gone = step == SessionStart::Step::Asked && !parts->bridge.Session();
  return step == SessionStart::Step::Failed || gone ? Progress::Failed : Progress::Waiting;
}

void SessionLink::AfterUpdate() {
  if (Parts* parts = g_parts) parts->loading.AfterUpdate();
}

}  // namespace remuda
