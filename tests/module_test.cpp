#include "module/module.h"

#include "false_server.h"
#include "module/start_options.h"

#include <doctest/doctest.h>
#include <windows.h>

#include <cstring>
#include <fstream>
#include <iterator>
#include <thread>

#include "engine/save_guard.h"
#include "fake_code.h"
#include "module/module_state.h"
#include "temp_dir.h"

using namespace remuda;
using namespace std::chrono_literals;

namespace {
// A false game: five functions in memory, with the real names of the sites.
struct FakeGame {
  FakeCode code{static_cast<int>(kSiteCount)};
  std::array<HookSite, kSiteCount> sites{};
  TempDir dir;
  ModuleConfig config;
  HANDLE ready = nullptr, stop = nullptr;
  ModuleResult result = ModuleResult::Refused;
  std::thread thread;

  FakeGame() {
    // Event names are shared by all programs, so two test programs must not use the same number.
    static std::uint32_t next_id = 0x80000000 | (GetCurrentProcessId() << 6);
    for (int i = 0; i < static_cast<int>(kSiteCount); ++i) {
      sites[i] = {Sites()[i].name, FakeCode::Rva(i), {}};
      std::memcpy(sites[i].expected.data(), code.At(i), 16);
    }
    config = {code.Base(), FakeCode::Size(), sites, true, next_id++, dir.path / "logs" / "game.log", 20ms, 5ms};
    ready = CreateEventW(nullptr, TRUE, FALSE, ReadyEventName(config.process_id).c_str());
    stop = CreateEventW(nullptr, TRUE, FALSE, StopEventName(config.process_id).c_str());
  }
  ~FakeGame() {
    Stop();
    CloseHandle(ready);
    CloseHandle(stop);
  }
  void Start() {
    thread = std::thread([this] { result = RunModule(config); });
    REQUIRE(WaitForSingleObject(ready, 5000) == WAIT_OBJECT_0);
  }
  void Stop() {
    SetEvent(stop);
    if (thread.joinable()) thread.join();
  }
  std::string ReadLog() const {
    std::ifstream file(config.log, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
  }
  bool LogHas(const std::string& text) const { return ReadLog().find(text) != std::string::npos; }
  bool WaitForLog(const std::string& text) const {
    for (int i = 0; i < 250 && !LogHas(text); ++i) std::this_thread::sleep_for(20ms);
    return LogHas(text);
  }
  bool Save(int& state, const char* name = "REDDEAD2HCOR0.SAV") {
    std::uint8_t storage[0x100]{};
    std::memcpy(storage + 0x54, &state, 4);
    using Write = bool (*)(void*, std::uint64_t, std::uint64_t, const wchar_t*, const char*, const void*, std::uint64_t, std::uint64_t, const char*);
    const bool answer = reinterpret_cast<Write>(code.At(kWriteSave))(storage, 2, 3, L"title", name, this, 7, 8, "details");
    std::memcpy(&state, storage + 0x54, 4);
    return answer;
  }
};
}  // namespace

TEST_CASE("a save gives success and the game never writes it") {
  FakeGame game;
  game.Start();
  CHECK(game.LogHas("start build=ok sites=ok\r\n"));
  const auto before = SaveGuard::Refused();
  int state = 0;
  CHECK(game.Save(state));
  CHECK(state == 7);
  CHECK(game.code.Calls(kWriteSave) == 0);
  CHECK(SaveGuard::Refused() == before + 1);
  CHECK(game.LogHas("save refused n="));
}

TEST_CASE("the multiplayer save goes to the memory of the game") {
  FakeGame game;
  game.Start();
  const auto before = SaveGuard::Refused();
  int state = 0;
  const char* name = "RDR2MPSAVE.SAV";
  CHECK(game.Save(state, name));
  CHECK(state == 0);  // the game sets the state, not the guard
  CHECK(SaveGuard::Refused() == before);
  const auto& record = game.code.RecordOf(kWriteSave);
  REQUIRE(record.calls == 1);
  CHECK(record.arguments[1] == 2);
  CHECK(record.arguments[2] == 3);
  CHECK(reinterpret_cast<const wchar_t*>(record.arguments[3]) == std::wstring(L"title"));
  CHECK(record.stack_arguments[0] == reinterpret_cast<std::uint64_t>(name));
  CHECK(record.stack_arguments[1] == reinterpret_cast<std::uint64_t>(&game));
  CHECK(record.stack_arguments[2] == 7);
  CHECK(record.stack_arguments[3] == 8);
  CHECK(reinterpret_cast<const char*>(record.stack_arguments[4]) == std::string("details"));
}

TEST_CASE("only the exact name of the multiplayer save goes through") {
  FakeGame game;
  game.Start();
  for (const char* name : {"RDR2MPSAVE.SAV2", "RDR2MPSAVE", "rdr2mpsave.sav", "RDR2SAVE0.SAV", "RDR2EXTRAS.SAV", "", static_cast<const char*>(nullptr)}) {
    int state = 0;
    CHECK(game.Save(state, name));
    CHECK(state == 7);
  }
  CHECK(game.code.Calls(kWriteSave) == 0);
}

TEST_CASE("the log does not grow with each save") {
  FakeGame game;
  game.Start();
  for (int i = 0; i < 1000; ++i) {
    int state = 0;
    game.Save(state);
  }
  const std::string log = game.ReadLog();
  CHECK(log.size() < 4000);
}

TEST_CASE("a save while the storage is busy gives no success, as in the game") {
  FakeGame game;
  game.Start();
  int state = 6;
  CHECK_FALSE(game.Save(state));
  CHECK(state == 6);
  CHECK(game.code.Calls(kWriteSave) == 0);
}

TEST_CASE("the cloud does not get the name of a save") {
  FakeGame game;
  game.Start();
  game.code.Call(kCloudSave);
  CHECK(game.code.Calls(kCloudSave) == 0);
  CHECK(game.LogHas("cloud refused n="));
}

TEST_CASE("the counters count and the functions of the game still run") {
  FakeGame game;
  game.Start();
  for (int i = 0; i < 3; ++i) game.code.Call(kPreUpdate);
  game.code.Call(kSendPacket);
  CHECK(game.code.Calls(kPreUpdate) == 3);
  CHECK(game.code.Calls(kSendPacket) == 1);
  CHECK(game.WaitForLog("pre_update=3 send_packet=1 unpack=0"));
  CHECK(game.LogHas("intact=1"));
}

TEST_CASE("the counters pass each argument and the result") {
  FakeGame game;
  game.Start();
  struct Counted {
    int site, arguments;
  };
  const Counted counted[] = {{kPreUpdate, 1}, {kSendPacket, 4}, {kUnpack, 4}};
  for (const auto& [site, arguments] : counted) {
    CAPTURE(Sites()[site].name);
    auto& record = game.code.RecordOf(site);
    record.result = 0x1122334455667788;
    const auto call = reinterpret_cast<std::uint64_t (*)(std::uint64_t, std::uint64_t, std::uint64_t, std::uint32_t)>(game.code.At(site));
    CHECK(call(0x1111111111111111, 0x2222222222222222, 0x3333333333333333, 0x44444444) == 0x1122334455667788);
    CHECK(record.arguments[0] == 0x1111111111111111);
    if (arguments < 4) continue;
    CHECK(record.arguments[1] == 0x2222222222222222);
    CHECK(record.arguments[2] == 0x3333333333333333);
    CHECK(static_cast<std::uint32_t>(record.arguments[3]) == 0x44444444);
  }
}

TEST_CASE("without a log there are no hooks") {
  FakeGame game;
  std::ofstream(game.dir.path / "logs") << "a file in the place of the folder";
  game.Start();
  game.Stop();
  CHECK(game.result == ModuleResult::Refused);
  game.code.Call(kWriteSave);
  CHECK(game.code.Calls(kWriteSave) == 1);
}

TEST_CASE("the player gets a warning if the guard is lost after a stop") {
  FakeGame game;
  game.Start();
  game.Stop();
  CHECK(ReadModuleState(game.config.process_id).saves_guarded);
  int warnings = 0;
  std::thread watch([&] { WatchSaveGuard(game.config, [&] { ++warnings; }); });
  std::this_thread::sleep_for(50ms);
  CHECK(ReadModuleState(game.config.process_id).saves_guarded);
  game.code.WriteReturn(kWriteSave, 42);
  watch.join();
  CHECK(warnings == 1);
  CHECK_FALSE(ReadModuleState(game.config.process_id).saves_guarded);
}

TEST_CASE("the save guard stays after a stop, and the counters do not") {
  FakeGame game;
  game.Start();
  game.Stop();
  CHECK(game.result == ModuleResult::Stopped);
  CHECK(game.LogHas("stop removed=1 saves=guarded"));
  int state = 0;
  CHECK(game.Save(state));
  CHECK(game.code.Calls(kWriteSave) == 0);
  CHECK(std::memcmp(game.code.At(kPreUpdate), game.sites[kPreUpdate].expected.data(), 16) == 0);
}

TEST_CASE("wrong bytes give no hooks at all") {
  FakeGame game;
  game.sites[kCloudSave].expected[3] ^= 1;
  game.Start();
  game.Stop();
  CHECK(game.result == ModuleResult::Refused);
  CHECK(game.LogHas("refused sites=cloud_save"));
  for (int i = 0; i < static_cast<int>(kSiteCount); ++i) {
    game.code.Call(i);
    CHECK(game.code.Calls(i) == 1);
  }
}

TEST_CASE("an unknown build gives no hooks at all") {
  FakeGame game;
  game.config.supported_build = false;
  game.Start();
  game.Stop();
  CHECK(game.result == ModuleResult::Refused);
  CHECK(game.LogHas("refused build"));
  game.code.Call(kWriteSave);
  CHECK(game.code.Calls(kWriteSave) == 1);
}

TEST_CASE("a changed hook ends Remuda, and Remuda does not write it again") {
  FakeGame game;
  game.Start();
  game.code.WriteReturn(kPreUpdate, 42);
  CHECK(game.WaitForLog("HOOK_CHANGED"));
  game.thread.join();
  CHECK(game.result == ModuleResult::HookChanged);
  CHECK(game.code.Call(kPreUpdate) == 42);
  CHECK(game.LogHas("saves=guarded"));
}

TEST_CASE("the log says so if somebody removes the save guard") {
  FakeGame game;
  game.Start();
  game.code.WriteReturn(kWriteSave, 42);
  CHECK(game.WaitForLog("saves=NOT_GUARDED"));
}

TEST_CASE("the tick line has a fixed form") {
  CHECK(FormatTick({10, 600, 1, 2, 3, true}) == "tick t=10 pre_update=600 send_packet=1 unpack=2 saves=3 intact=1");
}

TEST_CASE("the module starts in the world only when the launcher asks for it") {
  static constexpr GameData kData{0x1a00, 0x1a08, 0x1a10, 0x1a18, 0x1a20};
  FakeGame game;
  std::uint8_t saves[0x3000]{};
  const std::uint8_t* pointer = saves;
  std::memcpy(game.code.Base() + kData.saves, &pointer, sizeof pointer);
  SUBCASE("asked") {
    game.config.world = &kData;
    game.Start();
    CHECK(game.LogHas("start build=ok sites=ok world=1"));
    game.code.Call(kPreUpdate);
    CHECK(saves[0x292c] == 1);
    CHECK(game.code.Calls(kPreUpdate) == 1);
    // After the stop, the game does not hear from Remuda again.
    game.Stop();
    saves[0x292c] = 0;
    game.code.Call(kPreUpdate);
    CHECK(saves[0x292c] == 0);
  }
  SUBCASE("not asked") {
    game.Start();
    CHECK_FALSE(game.LogHas("world=1"));
    game.code.Call(kPreUpdate);
    CHECK(saves[0x292c] == 0);
  }
}

TEST_CASE("the module answers a session only when the launcher asks for one") {
  static constexpr GameData kWorld{0x1a00, 0x1a08, 0x1a10, 0x1a18, 0x1a20};
  static constexpr SessionData kSession{0x1a00, 0x1a28, 0x1a30, 0x1a38, 0x1a40, 0x1a48};
  FakeGame game;
  game.config.world = &kWorld;
  game.config.session = &kSession;
  // The state "loading", and a multiplayer manager that is on.
  const std::int32_t loading = 5;
  std::uint8_t manager[0x1700]{};
  manager[0x1634] = 1;
  const std::uint8_t* pointer = manager;
  std::memcpy(game.code.Base() + kSession.state, &loading, sizeof loading);
  std::memcpy(game.code.Base() + kSession.multiplayer, &pointer, sizeof pointer);
  game.Start();
  CHECK(game.LogHas("world=1 session=1"));
  game.code.Call(kPreUpdate);
  CHECK(manager[0x1634] == 0);
  // No session of ours: the request goes to the game.
  std::uint64_t request[16]{};
  reinterpret_cast<std::uint64_t (*)(void*, void*)>(game.code.At(kDoCmd))(manager, request);
  CHECK(game.code.Calls(kDoCmd) == 1);
  const std::int32_t playing = 3;
  std::memcpy(game.code.Base() + kSession.state, &playing, sizeof playing);
  game.Stop();
  CHECK(manager[0x1634] == 1);
}

TEST_CASE("the stage follows the world and then the session, and stays at the end") {
  using Step = WorldStart::Step;
  using Progress = SessionLink::Progress;
  const auto next = [](Step world, Progress session, bool with = true) { return NextStage(StartStage::None, world, with, session); };
  CHECK((next(Step::WaitTitle, Progress::Waiting) == StartStage::Intro));
  for (const Step step : {Step::WaitMission, Step::WaitPlayer, Step::WaitPlace}) CHECK((next(step, Progress::Waiting) == StartStage::World));
  CHECK((next(Step::Done, Progress::Waiting) == StartStage::Session));
  CHECK((next(Step::Done, Progress::Ready) == StartStage::InWorld));
  CHECK((next(Step::Done, Progress::Waiting, false) == StartStage::InWorld));
  CHECK((next(Step::Done, Progress::Failed) == StartStage::Failed));
  CHECK((next(Step::Failed, Progress::Waiting) == StartStage::Failed));
  // A later load, for example after a death, does not start the loading screen again.
  CHECK((NextStage(StartStage::InWorld, Step::WaitPlayer, true, Progress::Ready) == StartStage::InWorld));
}

TEST_CASE("the world starts only after the server accepts the player") {
  static constexpr GameData kWorld{0x1a00, 0x1a08, 0x1a10, 0x1a18, 0x1a20};
  FakeGame game;
  game.config.world = &kWorld;
  game.config.server = "127.0.0.1:30996";
  game.config.player_name = "John";
  // The title is ready, so that the start begins in the first permitted frame.
  const std::int32_t playing = 3;
  std::uint8_t object[0x1000]{};
  const std::uint8_t* pointer = object;
  std::memcpy(game.code.Base() + kWorld.state, &playing, sizeof playing);
  for (const auto offset : {kWorld.title, kWorld.menu, kWorld.hud}) std::memcpy(game.code.Base() + offset, &pointer, sizeof pointer);
  net::Bytes reply;
  bool accepted = false;
  SUBCASE("accepted") {
    reply = net::Encode(net::Welcome{.player = 1, .session = 1});
    accepted = true;
  }
  SUBCASE("refused") { reply = net::Encode(net::Refused{net::Reason::NameInUse}); }
  FalseServer server(30996, [&](const net::Message&) { return reply; });
  game.Start();
  const auto id = game.config.process_id;
  for (int i = 0; i < 500 && ReadModuleState(id).stage <= StartStage::Intro; ++i) {
    game.code.Call(kPreUpdate);
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  CHECK((ReadModuleState(id).stage == (accepted ? StartStage::World : StartStage::Failed)));
  CHECK((ReadModuleState(id).problem == (accepted ? StartProblem::None : StartProblem::ServerName)));
  CHECK(game.code.Calls(kResetGame) == (accepted ? 1 : 0));
}

TEST_CASE("the start options arrive complete, and text that is too long is refused") {
  const StartOptions options{.world = true, .session = true, .test_kill = false, .server = "192.168.1.20:30120", .player_name = "J\xC3\xBCrgen"};
  {
    const StartOptionsWriter writer(77'001, options);
    REQUIRE(writer.Ok());
    CHECK((ReadStartOptions(77'001) == options));
  }
  CHECK((ReadStartOptions(77'001) == StartOptions{}));
  CHECK_FALSE(StartOptionsWriter(77'001, {.player_name = std::string(64, 'a')}).Ok());
}
