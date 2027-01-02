#include "engine/game_link.h"

#include <doctest/doctest.h>

#include <array>
#include <cstring>
#include <string>

#include "engine/native_call.h"
#include "fake_code.h"

using namespace remuda;
using namespace std::chrono_literals;

namespace {
// False functions for each site, and false values where the game keeps its state.
struct FalseGame {
  static constexpr GameData kData{.state = 0x1a00, .title = 0x1a08, .menu = 0x1a10, .saves = 0x1a18, .hud = 0x1a20};
  FakeCode code{static_cast<int>(kSiteCount)};
  std::array<HookSite, kSiteCount> sites{};
  std::array<std::uint8_t, 0x3000> title{}, menu{}, saves{}, hud{};
  std::string log;

  FalseGame() {
    for (int i = 0; i < static_cast<int>(kSiteCount); ++i) sites[i] = {Sites()[i].name, FakeCode::Rva(i), {}};
    Point(kData.title, title.data());
    Point(kData.menu, menu.data());
    Point(kData.saves, saves.data());
    Point(kData.hud, hud.data());
    title[0x34] = 1;
    REQUIRE(GameLink::Install(code.Base(), sites, kData, [this](std::string_view text) { log += std::string(text) + "\n"; }));
  }
  ~FalseGame() { GameLink::Remove(); }
  void Point(std::uint32_t rva, void* object) { std::memcpy(code.Base() + rva, &object, sizeof object); }
  void State(std::int32_t state) { std::memcpy(code.Base() + kData.state, &state, sizeof state); }
  std::uint32_t Ask(const char* name) {
    std::uint32_t id = 99;
    const std::uint64_t argument = 7;
    reinterpret_cast<std::uint32_t* (*)(std::uint32_t*, const char*, const void*, std::uint32_t)>(code.At(kStartScript))(&id, name, &argument, 8);
    return id;
  }
  bool LogHas(const std::string& text) const { return log.find(text) != std::string::npos; }
};
}  // namespace

TEST_CASE("the link begins the new world when the title is ready, and not before") {
  FalseGame game;
  game.State(3);
  GameLink::OnFrame(1s);
  CHECK(game.code.Calls(kResetGame) == 0);
  game.title[0x34] = 0;
  game.menu[0x3c0] = 1;
  GameLink::OnFrame(2s);
  CHECK(game.code.Calls(kResetGame) == 0);
  game.menu[0x3c0] = 0;
  GameLink::OnFrame(3s);
  CHECK(game.code.Calls(kMapGraphics) == 1);
  CHECK(game.code.RecordOf(kMapGraphics).arguments[0] == reinterpret_cast<std::uint64_t>(game.hud.data()));
  CHECK(game.code.Calls(kResetGame) == 1);
  GameLink::OnFrame(4s);
  CHECK(game.code.Calls(kResetGame) == 1);
  CHECK(game.LogHas("world step=mission t=3000"));
  // The town starts inside the request for the first mission, because the game starts scripts only while a script runs.
  CHECK(game.code.Calls(kStartScript) == 0);
  game.Ask("$/content/frontier/missions/intro01/intro01");
  CHECK(game.code.Calls(kStartScript) == 3);
  GameLink::OnFrame(5s);
  game.Ask("$/content/frontier/missions/intro01/intro01");
  CHECK(game.code.Calls(kStartScript) == 3);
  CHECK(game.LogHas("world step=player"));
}

TEST_CASE("the link does nothing while the objects of the game do not exist") {
  FalseGame game;
  game.Point(FalseGame::kData.title, nullptr);
  game.Point(FalseGame::kData.menu, nullptr);
  game.Point(FalseGame::kData.saves, nullptr);
  game.State(3);
  GameLink::OnFrame(1s);
  CHECK(game.code.Calls(kResetGame) == 0);
  game.Point(FalseGame::kData.title, game.title.data());
  game.Point(FalseGame::kData.menu, game.menu.data());
  game.Point(FalseGame::kData.hud, nullptr);
  game.title[0x34] = 0;
  GameLink::OnFrame(2s);
  CHECK(game.code.Calls(kResetGame) == 0);
}

TEST_CASE("the game believes that it must not save") {
  FalseGame game;
  GameLink::OnFrame(1s);
  CHECK(game.saves[0x292c] == 1);
  for (const int site : {static_cast<int>(kSaveGame), static_cast<int>(kHardSave), static_cast<int>(kSoftSave)}) {
    std::uint64_t result = 5;
    NativeContext context{};
    context.result = &result;
    reinterpret_cast<Native>(game.code.At(site))(&context);
    CHECK(game.code.Calls(site) == 0);
    CHECK(result == (site == static_cast<int>(kSaveGame) ? 0u : 5u));
  }
}

TEST_CASE("scripts of the world start with their arguments, and other scripts do not") {
  FalseGame game;
  CHECK(game.Ask("$/content/frontier/pr_frontier") == 99u);  // the false function writes no id
  REQUIRE(game.code.Calls(kStartScript) == 1);
  CHECK(game.code.RecordOf(kStartScript).arguments[3] == 8u);
  CHECK(game.Ask("$/content/ambient/town/beat_duel_rude") == 0u);
  CHECK(game.Ask(nullptr) == 0u);
  CHECK(game.code.Calls(kStartScript) == 1);
  CHECK(game.LogHas("script refused bytes=8 name=$/content/ambient/town/beat_duel_rude"));
}

TEST_CASE("the town does not start before the new world begins") {
  FalseGame game;
  game.Ask("$/content/frontier/missions/intro01/intro01");
  CHECK(game.code.Calls(kStartScript) == 0);
}

TEST_CASE("messages about the story journal do not show, and other messages do") {
  FalseGame game;
  const auto show = [&](const char* key) { CallNative(game.code.At(kShowMessage), 5.0f, static_cast<const void*>(key)); };
  show("out_Journal_Add");
  show("OUT_JOURNAL_ADD");
  CHECK(game.code.Calls(kShowMessage) == 0);
  show("out_other");
  show(nullptr);
  CHECK(game.code.Calls(kShowMessage) == 2);
}

TEST_CASE("tips of the story do not show") {
  FalseGame game;
  for (const int site : {static_cast<int>(kShowTip), static_cast<int>(kShowTipFormat)}) {
    CallNative(game.code.At(site), 5.0f);
    CHECK(game.code.Calls(site) == 0);
  }
}

TEST_CASE("after a death, the town starts again with the world") {
  FalseGame game;
  const auto ask = [&] { return game.Ask("$/content/frontier/missions/intro01/intro01"); };
  // A player with the id 7: mov rax, [rcx]; mov dword [rax], 7; ret
  const std::uint8_t player[] = {0x48, 0x8B, 0x01, 0xC7, 0x00, 7, 0, 0, 0, 0xC3};
  std::memcpy(game.code.At(kGetPlayer), player, sizeof player);
  FlushInstructionCache(GetCurrentProcess(), game.code.At(kGetPlayer), sizeof player);
  game.State(3);
  game.title[0x34] = 0;
  GameLink::OnFrame(1s);
  ask();
  GameLink::OnFrame(2s);
  GameLink::KillPlayer();  // too early
  CHECK(game.code.Calls(kKillActor) == 0);
  GameLink::OnFrame(3s);
  CHECK(game.code.Calls(kTeleport) == 1);
  CHECK_FALSE(GameLink::WorldReady());
  GameLink::OnFrame(6s);
  REQUIRE(GameLink::WorldReady());
  CHECK(game.code.Calls(kFadeIn) == 1);
  ask();
  CHECK(game.code.Calls(kStartScript) == 3);  // the town still runs
  GameLink::KillPlayer();
  CHECK(game.code.Calls(kKillActor) == 1);

  game.State(5);
  CHECK_FALSE(GameLink::WorldReady());
  GameLink::OnFrame(7s);
  ask();
  ask();
  CHECK(game.code.Calls(kStartScript) == 6);  // one time for each load
  GameLink::OnFrame(7100ms);
  game.State(3);
  CHECK_FALSE(GameLink::WorldReady());
  GameLink::OnFrame(8s);
  CHECK(game.code.Calls(kTeleport) == 2);
  GameLink::OnFrame(11s);
  CHECK(game.code.Calls(kFadeIn) == 2);
  CHECK(GameLink::WorldReady());
  ask();
  CHECK(game.code.Calls(kStartScript) == 6);
}

TEST_CASE("after the link stops, the game starts all scripts") {
  FalseGame game;
  GameLink::Remove();
  game.Ask("$/content/ambient/town/beat_duel_rude");
  CHECK(game.code.Calls(kStartScript) == 1);
}

TEST_CASE("a native gets its arguments in the form of the game") {
  static std::uint64_t seen[3];
  static int count;
  const Native native = [](NativeContext* context) {
    count = context->count;
    for (int i = 0; i < 3; ++i) seen[i] = context->arguments[i];
    *context->result = 42;
  };
  const float place[3]{};
  CHECK(CallNative(reinterpret_cast<void*>(native), -1, 1.0f, static_cast<const void*>(place)) == 42u);
  CHECK(count == 3);
  CHECK(seen[0] == 0xFFFFFFFFu);
  CHECK(seen[1] == 0x3F800000u);
  CHECK(seen[2] == reinterpret_cast<std::uint64_t>(place));
}
