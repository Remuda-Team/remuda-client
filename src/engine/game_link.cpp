#include "engine/game_link.h"

#include <windows.h>

#include <array>
#include <cstring>
#include <format>
#include <string>

#include "engine/hook_set.h"
#include "engine/native_call.h"
#include "engine/script_rules.h"

namespace remuda {
namespace {
constexpr GameData kRealData{.state = 0x22d9bd0, .title = 0x2ac50d0, .menu = 0x2aac8b8, .saves = 0x2c456e8, .hud = 0x2c456c8};
constexpr std::size_t kTitleDrawn = 0x34, kMenuDrawn = 0x3c0, kSavesOff = 0x292c;
constexpr int kPlaying = 3, kLoading = 5;
constexpr int kLoggedScripts = 300;

constexpr const char* kRegion = "$/content/frontier/cholla_springs/chollasprings";
constexpr const char* kTown = "$/content/frontier/cholla_springs/armadillo/armadillo";
constexpr const char* kPeople = "$/content/init/pop/arm_population";
// The open street in Armadillo.
constexpr std::array<float, 3> kArmadillo{-2147.0f, 16.8f, 2603.4f};
std::array<float, 3> g_spawn = kArmadillo;

using StartScript = std::uint32_t* (*)(std::uint32_t* id, const char* name, const void* arguments, std::uint32_t bytes);

std::uint8_t* g_image = nullptr;
std::span<const HookSite> g_sites;
GameData g_data{};
GameLink::Report g_report;
HookSet* g_hooks = nullptr;
WorldStart g_start;
StartScript g_start_script = nullptr;
Native g_show_message = nullptr;
std::uint32_t g_region_id = 0;
bool g_mission_asked = false;
int g_logged = 0;

void* At(SiteIndex site) { return g_image + g_sites[site].rva; }
template <typename T>
T Read(const std::uint8_t* address) {
  T value;
  std::memcpy(&value, address, sizeof value);
  return value;
}
std::uint8_t* Object(std::uint32_t rva) { return Read<std::uint8_t*>(g_image + rva); }

std::uint32_t StartTownScript(const char* name, std::uint64_t argument) {
  std::uint32_t id = 0;
  g_start_script(&id, name, &argument, sizeof argument);
  g_report(std::format("town id={:#x} name={}", id, name));
  return id;
}

// The game can start a script only while another script runs: it reads the current script, which is empty in a frame.
// So the town starts inside the request for the first mission.
// After a death the game loads the world again and asks again, because the town scripts are gone.
void OnFirstMission() {
  const WorldStart::Step step = g_start.Current();
  const bool again = step == WorldStart::Step::Done && Read<std::int32_t>(g_image + g_data.state) == kLoading;
  if (g_mission_asked || (step != WorldStart::Step::WaitMission && !again)) return;
  g_mission_asked = true;
  g_region_id = StartTownScript(kRegion, 5);
  StartTownScript(kTown, 15);
  StartTownScript(kPeople, 15);
}

// The game can load more slowly while its window is not in front.
bool InFront() {
  DWORD process = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &process);
  return process == GetCurrentProcessId();
}

std::uint32_t* OnStartScript(std::uint32_t* id, const char* name, const void* arguments, std::uint32_t bytes) {
  const ScriptAnswer answer = RuleFor(name ? name : "");
  if (g_logged < kLoggedScripts) {
    ++g_logged;
    const char* text = answer == ScriptAnswer::Start ? "start" : answer == ScriptAnswer::Refuse ? "refused" : "first_mission";
    g_report(std::format("script {} bytes={} name={}", text, bytes, name ? name : ""));
  }
  if (answer == ScriptAnswer::Start) return g_start_script(id, name, arguments, bytes);
  if (answer == ScriptAnswer::FirstMission) OnFirstMission();
  *id = answer == ScriptAnswer::FirstMission ? g_region_id : 0;
  return id;
}

void OnSaveRequest(NativeContext* context) {
  if (context->result) *context->result = 0;
}
// Remuda has no story journal, so "... Menu Entry Added" must not show. Argument 1 is the key of the text.
void OnShowMessage(NativeContext* context) {
  const auto* key = reinterpret_cast<const char*>(context->arguments[1]);
  if (key && _stricmp(key, "out_journal_add") == 0) return;
  g_show_message(context);
}
// For script functions that give no answer: the two quiet saves, and the tips of the story.
void DoNothing(NativeContext*) {}

class RealGame : public GameActions {
 public:
  void LoadMapGraphics() override {
    reinterpret_cast<void (*)(void*)>(At(kMapGraphics))(Object(g_data.hud));
  }
  void StartNewWorld() override { CallNative(At(kResetGame)); }
  void PlacePlayer() override {
    CallNative(At(kReleasePlace));
    CallNative(At(kCutsceneMode), 0);
    CallNative(At(kTeleport), Player(), static_cast<const void*>(g_spawn.data()), 1, 1, 1);
  }
  void ShowWorld() override { CallNative(At(kFadeIn), 1.0f, 0); }

  static std::uint32_t Player() { return static_cast<std::uint32_t>(CallNative(At(kGetPlayer), 0)); }
};
RealGame g_game;
}  // namespace

const GameData& RealGameData() { return kRealData; }

bool GameLink::Install(std::uint8_t* image, std::span<const HookSite> sites, const GameData& data, Report report) {
  if (g_hooks) return false;
  g_image = image;
  g_sites = sites;
  g_data = data;
  g_report = std::move(report);
  g_start = {};
  g_region_id = 0;
  g_mission_asked = false;
  g_spawn = kArmadillo;
  g_logged = 0;
  void* unused[5]{};
  const std::array requests{
      HookRequest{At(kStartScript), reinterpret_cast<void*>(&OnStartScript), reinterpret_cast<void**>(&g_start_script)},
      HookRequest{At(kSaveGame), reinterpret_cast<void*>(&OnSaveRequest), &unused[0]},
      HookRequest{At(kHardSave), reinterpret_cast<void*>(&DoNothing), &unused[1]},
      HookRequest{At(kSoftSave), reinterpret_cast<void*>(&DoNothing), &unused[2]},
      HookRequest{At(kShowMessage), reinterpret_cast<void*>(&OnShowMessage), reinterpret_cast<void**>(&g_show_message)},
      HookRequest{At(kShowTip), reinterpret_cast<void*>(&DoNothing), &unused[3]},
      HookRequest{At(kShowTipFormat), reinterpret_cast<void*>(&DoNothing), &unused[4]}};
  auto* hooks = new HookSet;
  if (!hooks->Install(requests)) {
    delete hooks;
    return false;
  }
  g_hooks = hooks;
  return true;
}

bool GameLink::Intact() { return g_hooks && g_hooks->Intact(); }

void GameLink::Remove() {
  if (!g_hooks) return;
  g_hooks->Remove();
  delete g_hooks;
  g_hooks = nullptr;
}

void GameLink::OnFrame(std::chrono::milliseconds now) {
  if (std::uint8_t* saves = Object(g_data.saves)) saves[kSavesOff] = 1;
  const WorldStart::Step before = g_start.Current();
  if (before == WorldStart::Step::Failed) return;

  const std::uint8_t* title = Object(g_data.title);
  const std::uint8_t* menu = Object(g_data.menu);
  GameView view;
  view.state = Read<std::int32_t>(g_image + g_data.state);
  // Without these objects, the game is not ready.
  view.title_drawn = !title || !menu || !Object(g_data.hud) || title[kTitleDrawn] != 0 || menu[kMenuDrawn] != 0;
  view.mission_asked = g_mission_asked;
  const bool needs_player = before == WorldStart::Step::WaitPlayer || before == WorldStart::Step::WaitPlace;
  view.has_player = needs_player && view.state == kPlaying && RealGame::Player() != 0;

  const WorldStart::Step after = g_start.OnFrame(view, g_game, now);
  if (after == before) return;
  g_mission_asked = false;
  g_report(after == WorldStart::Step::Failed
               ? std::format("world failed in={} state={} t={}", Name(g_start.FailedIn()), view.state, now.count())
               : std::format("world step={} t={} front={}", Name(after), now.count(), InFront() ? 1 : 0));
}

void GameLink::SetSpawn(float x, float y, float z) { g_spawn = {x, y, z}; }

WorldStart::Step GameLink::Step() { return g_start.Current(); }

bool GameLink::WorldReady() { return g_hooks && g_start.Current() == WorldStart::Step::Done && Read<std::int32_t>(g_image + g_data.state) != kLoading; }

void GameLink::KillPlayer() {
  if (!WorldReady()) return;
  if (const std::uint32_t player = RealGame::Player()) CallNative(At(kKillActor), player);
}

}  // namespace remuda
