#include "module/module.h"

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
  bool Save(int& state) {
    std::uint8_t storage[0x100]{};
    std::memcpy(storage + 0x54, &state, 4);
    const bool answer = reinterpret_cast<bool (*)(void*)>(code.At(kWriteSave))(storage);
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
