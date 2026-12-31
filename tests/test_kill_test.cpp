#include "client/test_kill.h"

#include <doctest/doctest.h>

#include <vector>

using namespace remuda;

namespace {

uint32_t actor;
bool alive;
std::vector<uint32_t> killed;

void PlayerActor(NativeCall* call) { *static_cast<uint32_t*>(call->result) = actor; }
void Kill(NativeCall* call) {
  CHECK(call->count == 1);
  killed.push_back(static_cast<uint32_t>(call->arguments[0]));
  alive = false;
}
void IsAlive(NativeCall* call) {
  CHECK(static_cast<uint32_t>(call->arguments[0]) == actor);
  *static_cast<uint32_t*>(call->result) = alive ? 1 : 0;
}

}  // namespace

TEST_CASE("the player is killed once for every request, and only while alive") {
  actor = 0x20005;
  alive = true;
  killed.clear();
  bool asked = false;
  std::vector<std::string> lines;
  TestKill tool({PlayerActor, Kill, IsAlive}, [&] { return std::exchange(asked, false); },
                [&](const std::string& line) { lines.push_back(line); });
  tool.OnFrame();
  CHECK(killed.empty());
  CHECK(lines == std::vector<std::string>{"player alive=1"});
  asked = true;
  tool.OnFrame();
  tool.OnFrame();
  CHECK(killed == std::vector<uint32_t>{0x20005});
  CHECK(lines == std::vector<std::string>{"player alive=1", "test kill", "player alive=0"});
  asked = true;
  tool.OnFrame();
  CHECK(killed.size() == 1);
  CHECK(lines.back() == "test kill blocked=not_alive");

  // While the world loads there is no character.
  actor = 0;
  asked = true;
  tool.OnFrame();
  CHECK(lines.back() == "test kill blocked=not_alive");
  CHECK(killed.size() == 1);
  actor = 0x30007;
  alive = true;
  tool.OnFrame();
  CHECK(lines.back() == "player alive=1");
}

TEST_CASE("the functions for the test tool are known for this build") {
  REQUIRE(KillSites().size() == 3);
  CHECK(KillSites()[0].rva == 0xad7bf0);
  CHECK(KillSites()[1].rva == 0xad2ec0);
  CHECK(KillSites()[2].rva == 0xad2ee0);
}
