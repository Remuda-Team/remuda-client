#include "client/client.h"

#include <doctest/doctest.h>

#include <cstring>
#include <fstream>
#include <thread>

#include "client/game_address.h"
#include "local_server.h"
#include "net/relay_client.h"
#include "support.h"

using namespace remuda;
using namespace std::chrono_literals;

namespace {

// Three tiny functions that stand in for the game's. The first returns its argument plus 7, the
// others return their fourth argument, so a lost argument or result would show.
constexpr std::array<uint8_t, 16> kPlusSeven = {0x48, 0x8d, 0x41, 0x07, 0xc3, 0x90, 0x90, 0x90,
                                                0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
constexpr std::array<uint8_t, 16> kFourth = {0x44, 0x89, 0xc8, 0x90, 0x90, 0xc3, 0x90, 0x90,
                                             0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
// Returns the last of ten arguments.
constexpr std::array<uint8_t, 16> kLast = {0x48, 0x8b, 0x44, 0x24, 0x50, 0xc3, 0x90, 0x90,
                                           0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
constexpr HookSite kFakeSites[] = {
    {"pre_update", 0x1000, kPlusSeven},
    {"send_packet", 0x1100, kFourth},
    {"unpack", 0x1200, kFourth},
    {"receive", 0x1300, kPlusSeven},
    {"do_cmd", 0x1400, kPlusSeven},
    {"session_host", 0x1500, kLast},
    {"host_session", 0x1600, kFourth},  // answers 16, which is yes
};

// A port on which nothing answers.
constexpr uint16_t kNoServer = 1;

// The size and offsets of the real game, with only the pages a test needs.
class FakeGame {
 public:
  static constexpr size_t kSize = 0x2c46000;
  FakeGame() {
    base_ = static_cast<uint8_t*>(VirtualAlloc(nullptr, kSize, MEM_RESERVE, PAGE_NOACCESS));
    REQUIRE(base_);
    Commit(0x1000, PAGE_EXECUTE_READWRITE);
    for (const auto& site : kFakeSites) {
      std::memcpy(base_ + site.rva, site.expected.data(), site.expected.size());
    }
  }
  ~FakeGame() { VirtualFree(base_, 0, MEM_RELEASE); }
  void Commit(size_t rva, DWORD access = PAGE_READWRITE) {
    REQUIRE(VirtualAlloc(base_ + rva, 1, MEM_COMMIT, access));
  }
  template <typename T>
  void Put(size_t rva, T value) {
    std::memcpy(base_ + rva, &value, sizeof(value));
  }
  std::span<const uint8_t> Image() const { return {base_, kSize}; }
  uint8_t* At(size_t rva) const { return base_ + rva; }
  uint64_t PreUpdate(uint64_t self) const { return Call(0x1000, self); }
  uint64_t Receive(uint64_t self) const { return Call(0x1300, self); }
  uint64_t Call(size_t rva, uint64_t self) const {
    return reinterpret_cast<uint64_t (*)(uint64_t)>(base_ + rva)(self);
  }
  uint64_t Packet(size_t rva, uint32_t fourth, GameAddress to = {}) const {
    const uint8_t packet[1024] = {0, 200};
    return reinterpret_cast<uint64_t (*)(void*, const GameAddress*, const uint8_t*, uint32_t)>(
        base_ + rva)(nullptr, &to, packet, fourth);
  }

 private:
  uint8_t* base_;
};

// Runs the client on its own thread, as it does in the game, and stops it at the end.
class RunningClient {
 public:
  RunningClient(const FakeGame& game, std::span<const HookSite> sites,
                std::chrono::milliseconds tickEvery = 20ms, const std::string& logFolder = "logs",
                uint16_t relayPort = kNoServer)
      : folder_(L"client"),
        ready_(CreateEventW(nullptr, TRUE, FALSE, nullptr)),
        stop_(CreateEventW(nullptr, TRUE, FALSE, nullptr)),
        host_(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {
    ClientConfig config{.image = game.Image(),
                        .sites = sites,
                        .logFile = folder_.Path() / logFolder / "client.log",
                        .ready = ready_,
                        .stop = stop_,
                        .host = host_,
                        .tickEvery = tickEvery,
                        .settle = 1ms,
                        .relayPort = relayPort};
    log_ = config.logFile;
    std::ofstream(folder_.Path() / "a file") << "x";
    thread_ = std::thread([config] { RunClient(config); });
    REQUIRE(WaitForSingleObject(ready_, 5000) == WAIT_OBJECT_0);
  }
  ~RunningClient() {
    Stop();
    CloseHandle(ready_);
    CloseHandle(stop_);
    CloseHandle(host_);
  }
  void AskToHost() { SetEvent(host_); }
  void Stop() {
    SetEvent(stop_);
    if (thread_.joinable()) thread_.join();
  }
  std::vector<std::string> Lines() const { return ReadLines(log_); }
  bool HasLogged(const std::string& text) const {
    for (const auto& line : Lines()) {
      if (line.find(text) != std::string::npos) return true;
    }
    return false;
  }
  bool EventuallyLogs(const std::string& text) const {
    return Eventually([&] { return HasLogged(text); });
  }

 private:
  TempFolder folder_;
  std::filesystem::path log_;
  HANDLE ready_;
  HANDLE stop_;
  HANDLE host_;
  std::thread thread_;
};

}  // namespace

TEST_CASE("log lines have the format the launcher and the test notes rely on") {
  CHECK(FormatTick({.seconds = 10, .preUpdate = 600, .intact = true}) ==
        "tick t=10 pre_update=600 send_packet=0 unpack=0 receive=0 player=0 relayed_out=0 "
        "relayed_in=0 intact=1");
  CHECK(FormatProbe({.manager = 1, .netState = 0, .allocator = 1, .players = 1, .playerIndex = 0}) ==
        "probe manager=1 net_state=0 allocator=1 players=1 player_index=0");
  CHECK(FormatProbe({}) ==
        "probe manager=-1 net_state=-1 allocator=-1 players=-1 player_index=-1");
}

TEST_CASE("calls are counted and passed through unchanged") {
  FakeGame game;
  RunningClient client(game, kFakeSites);
  CHECK(game.PreUpdate(100) == 107);
  CHECK(game.PreUpdate(200) == 207);
  CHECK(game.Packet(0x1100, 42) == 42);
  CHECK(game.Packet(0x1200, 43) == 43);
  CHECK(game.Packet(0x1200, 44) == 44);
  CHECK(game.Packet(0x1200, 45) == 45);
  CHECK(game.Receive(300) == 307);
  CHECK(client.EventuallyLogs(
      "pre_update=2 send_packet=1 unpack=3 receive=1 player=0 relayed_out=0 relayed_in=0 intact=1"));
  CHECK(client.Lines().front() == "start build_sites=ok");
}

TEST_CASE("session requests go to the game when nobody asked to host") {
  FakeGame game;
  RunningClient client(game, kFakeSites);
  uint8_t inner[0x700] = {};
  uint8_t request[0x200] = {};
  uint8_t status[8] = {};
  const auto doCmd = reinterpret_cast<uint64_t (*)(void*, void*)>(game.At(0x1400));
  CHECK(doCmd(inner, request) == reinterpret_cast<uint64_t>(inner) + 7);
  const auto host = reinterpret_cast<uint64_t (*)(void*, void*, int, int, int, void*, uint32_t,
                                                  void*, uint32_t, void*)>(game.At(0x1500));
  CHECK(host(nullptr, nullptr, 2, 16, 0, nullptr, 8, nullptr, 0, status) ==
        reinterpret_cast<uint64_t>(status));
}

TEST_CASE("asked to host, the client takes a session from start to finish") {
  LocalServer server;
  FakeGame game;
  game.Commit(0x2c45000);
  alignas(8) uint8_t manager[0xd00] = {};
  alignas(8) uint8_t holder[0x2940] = {};
  alignas(8) uint8_t player[0x7a0] = {};
  std::vector<uint8_t> sessions(0x3350 * 2);
  const auto put = [](uint8_t* at, auto value) { std::memcpy(at, &value, sizeof(value)); };
  game.Put(0x2c45620, static_cast<void*>(manager));
  game.Put(0x2c455d8, uint64_t{1});
  game.Put(0x2c456e8, static_cast<void*>(holder));
  put(manager + 0x4c, 1);
  put(manager + 0xcf0, static_cast<void*>(player));
  put(manager + 0xcf8, static_cast<void*>(sessions.data()));

  RunningClient client(game, kFakeSites, 20ms, "logs", server.Port());
  REQUIRE(client.EventuallyLogs(" player=1 "));
  CHECK_FALSE(client.HasLogged("session "));
  client.AskToHost();
  REQUIRE(Eventually([&] {
    game.PreUpdate(1);
    return client.HasLogged("host asked result=1");
  }));
  CHECK(client.EventuallyLogs(
      "session state=-1 members=-1 relayed_out=0 relayed_in=0 stage=armed"));

  // From here on, what the real game does after that call.
  uint8_t* session = sessions.data() + 0x1a0;
  uint8_t* inner = session + 0xca0;
  const auto host = reinterpret_cast<uint64_t (*)(void*, void*, int, int, int, void*, uint32_t,
                                                  void*, uint32_t, uint64_t)>(game.At(0x1500));
  CHECK(host(session, player, 2, 16, 0, nullptr, 8, nullptr, 0, 1) == 1);
  const auto doCmd = reinterpret_cast<uint64_t (*)(void*, void*)>(game.At(0x1400));
  const auto request = [&](int type) {
    alignas(8) uint8_t bytes[0x200] = {};
    int32_t overall[2] = {};
    put(bytes + 0x8, type);
    put(bytes + 0x18, static_cast<void*>(overall));
    CHECK(doCmd(inner, bytes) == 1);
    CHECK(Eventually([&] {
      game.PreUpdate(1);
      return bytes[0x28] == 3;
    }));
    put(inner + 0x6f0, uint64_t{0});
  };
  request(0);
  put(inner + 0x8, 2);
  CHECK(client.EventuallyLogs("session state=2 members=0 relayed_out=0 relayed_in=0 stage=hosted"));
  request(5);
  put(inner + 0x5e8, 1);
  CHECK(client.EventuallyLogs("session state=2 members=1 relayed_out=0 relayed_in=0 stage=idle"));
  CHECK(CountStarting(client.Lines(), "host ") == 1);
}

TEST_CASE("asked to host without a server, the client says why not") {
  FakeGame game;
  RunningClient client(game, kFakeSites);
  client.AskToHost();
  CHECK(Eventually([&] {
    game.PreUpdate(1);
    return client.HasLogged("host blocked=no_manager");
  }));
  CHECK_FALSE(client.HasLogged("session "));
}

TEST_CASE("the game's packets travel through the relay in both directions") {
  LocalServer server;
  RelayClient other;
  other.Start(server.Port());
  FakeGame game;
  RunningClient client(game, kFakeSites, 20ms, "logs", server.Port());
  REQUIRE(Eventually([&] { return other.Connected(); }));
  // Whoever connected first has ID 1.
  const auto mine = static_cast<uint16_t>(other.Id() == 1 ? 2 : 1);
  REQUIRE(client.EventuallyLogs(" player=" + std::to_string(mine)));

  // The fake game would return 10, the relay returns 0.
  CHECK(game.Packet(0x1100, 10, ToGameAddress(other.Id())) == 0);
  std::vector<Received> got;
  REQUIRE(Eventually([&] { return !(got = other.TakeReceived()).empty(); }));
  CHECK(got[0].sender == mine);
  CHECK(got[0].payload.size() == 210);

  REQUIRE(other.SendGame(mine, std::vector<uint8_t>{0, 4, 0, 0}));
  CHECK(Eventually([&] {
    CHECK(game.Receive(1) == 8);
    return client.HasLogged("unpack=1");
  }));
  CHECK(client.EventuallyLogs("relayed_out=1 relayed_in=1"));
}

TEST_CASE("stopping takes the hooks out and leaves the game working") {
  FakeGame game;
  RunningClient client(game, kFakeSites);
  client.Stop();
  CHECK(client.Lines().back() == "stop removed=1");
  CHECK(std::memcmp(game.At(0x1000), kPlusSeven.data(), 16) == 0);
  CHECK(std::memcmp(game.At(0x1200), kFourth.data(), 16) == 0);
  CHECK(game.PreUpdate(1) == 8);
}

TEST_CASE("one different byte means nothing is hooked") {
  FakeGame game;
  *game.At(0x1200 + 15) = 0xcc;
  RunningClient client(game, kFakeSites);
  CHECK(client.EventuallyLogs("refused sites=unpack"));
  CHECK(std::memcmp(game.At(0x1000), kPlusSeven.data(), 16) == 0);
}

TEST_CASE("a hook that is overwritten is reported once and never put back") {
  FakeGame game;
  RunningClient client(game, kFakeSites);
  std::memcpy(game.At(0x1000), kPlusSeven.data(), 16);
  FlushInstructionCache(GetCurrentProcess(), game.At(0x1000), 16);
  REQUIRE(client.EventuallyLogs("HOOK_CHANGED t="));
  std::this_thread::sleep_for(100ms);
  CHECK(CountStarting(client.Lines(), "HOOK_CHANGED") == 1);
  CHECK(CountStarting(client.Lines(), "tick") >= 1);
  CHECK(client.Lines().back().starts_with("HOOK_CHANGED"));
  CHECK(std::memcmp(game.At(0x1000), kPlusSeven.data(), 16) == 0);
  // The other two hooks are taken out too: the game has reacted, so Remuda gets out of the way.
  CHECK(client.Lines().back().ends_with(" removed=1"));
  CHECK(std::memcmp(game.At(0x1100), kFourth.data(), 16) == 0);
  CHECK(std::memcmp(game.At(0x1200), kFourth.data(), 16) == 0);
  client.Stop();
  CHECK(client.Lines().back() == "stop removed=1");
}

TEST_CASE("a hook that is overwritten just before stopping is still reported") {
  FakeGame game;
  RunningClient client(game, kFakeSites, 1h);
  *game.At(0x1100) = 0xcc;
  client.Stop();
  const auto lines = client.Lines();
  REQUIRE(lines.size() == 3);
  CHECK(lines[1].starts_with("HOOK_CHANGED t="));
  CHECK(lines[2] == "stop removed=0");
  CHECK(*game.At(0x1100) == 0xcc);
}

TEST_CASE("without a log nothing is hooked") {
  FakeGame game;
  RunningClient client(game, kFakeSites, 20ms, "a file");
  CHECK(std::memcmp(game.At(0x1000), kPlusSeven.data(), 16) == 0);
  CHECK(std::memcmp(game.At(0x1200), kFourth.data(), 16) == 0);
}

// Cannot be undone, so CTest runs this one in a program of its own.
TEST_CASE("locked: hooks that cannot be taken out are not reported as removed" *
          doctest::skip()) {
  FakeGame game;
  RunningClient client(game, kFakeSites);
  PROCESS_MITIGATION_DYNAMIC_CODE_POLICY policy{};
  policy.ProhibitDynamicCode = 1;
  REQUIRE(SetProcessMitigationPolicy(ProcessDynamicCodePolicy, &policy, sizeof(policy)));
  client.Stop();
  CHECK(*game.At(0x1000) == 0xe9);
  CHECK(client.Lines().back() == "stop removed=0");
}

TEST_CASE("the probe reads the game's network state") {
  FakeGame game;
  game.Commit(0x2c45000);
  uint8_t manager[0xd00] = {};
  uint8_t indexHolder[0x2940] = {};
  const int netState = 2;
  const int playerIndex = 3;
  const uint64_t somewhere = 0x1234;
  std::memcpy(manager + 0x4c, &netState, 4);
  std::memcpy(indexHolder + 0x2938, &playerIndex, 4);

  // Nothing set up yet: the pointers are readable but null.
  CHECK(FormatProbe(ReadProbe(game.Image())) ==
        "probe manager=0 net_state=-1 allocator=0 players=-1 player_index=-1");

  game.Put(0x2c45620, static_cast<void*>(manager));
  game.Put(0x2c456e8, static_cast<void*>(indexHolder));
  CHECK(FormatProbe(ReadProbe(game.Image())) ==
        "probe manager=1 net_state=2 allocator=0 players=0 player_index=3");

  game.Put(0x2c455d8, somewhere);
  std::memcpy(manager + 0xcf0, &somewhere, 8);
  CHECK(FormatProbe(ReadProbe(game.Image())) ==
        "probe manager=1 net_state=2 allocator=1 players=1 player_index=3");
}

TEST_CASE("the probe survives memory that cannot be read") {
  FakeGame game;  // the page with the pointers is not there
  CHECK(FormatProbe(ReadProbe(game.Image())) == FormatProbe({}));
  CHECK(FormatProbe(ReadProbe({})) == FormatProbe({}));
  game.Commit(0x2c45000);
  game.Put(0x2c45620, uint64_t{0x10});  // a pointer to nowhere
  CHECK(ReadProbe(game.Image()).manager == 1);
  CHECK(ReadProbe(game.Image()).netState == -1);
}

TEST_CASE("the client refuses a program that is not the game, which keeps running") {
  TempFolder folder(L"other copy");
  std::filesystem::copy(BinFolder() / "remuda_client.dll", folder.Path());
  const auto dll = (BinFolder() / "remuda_client.dll").wstring();
  const auto copy = (folder.Path() / "remuda_client.dll").wstring();
  ChildProcess game(BinFolder() / "dummy_game.exe",
                    {L"--load", dll, L"--load", dll, L"--load", copy});
  const std::string name = "client-" + std::to_string(game.Pid()) + ".log";
  // Either copy may be the first to run. What matters is that only one does.
  const auto lines = [&] {
    auto all = ReadLines(BinFolder() / "logs" / name);
    for (const auto& line : ReadLines(folder.Path() / "logs" / name)) all.push_back(line);
    return all;
  };
  REQUIRE(Eventually([&] { return !lines().empty(); }));
  std::this_thread::sleep_for(200ms);
  CHECK(lines() == std::vector<std::string>{"refused sites=pre_update,send_packet,unpack,receive,do_cmd,session_host,host_session"});
  CHECK(game.Running());
}
