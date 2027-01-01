#include "engine/hook_set.h"

#include <doctest/doctest.h>

#include <array>
#include <cstring>

#include "fake_code.h"

using namespace remuda;

namespace {
using Function = int (*)();
Function original_a = nullptr;
Function original_b = nullptr;
int DetourA() { return original_a() + 100; }
int DetourB() { return original_b() + 100; }

HookRequest A(FakeCode& code) { return {code.At(0), reinterpret_cast<void*>(&DetourA), reinterpret_cast<void**>(&original_a)}; }
HookRequest B(FakeCode& code) { return {code.At(1), reinterpret_cast<void*>(&DetourB), reinterpret_cast<void**>(&original_b)}; }
}  // namespace

TEST_CASE("a hook runs, and the original still works") {
  FakeCode code(2);
  HookSet set;
  REQUIRE(set.Install(std::array{A(code), B(code)}));
  CHECK(set.Intact());
  CHECK(code.Call(0) == 101);
  CHECK(code.Call(1) == 101);
  set.Remove();
  CHECK(code.Call(0) == 1);
  CHECK(code.Call(1) == 1);
}

TEST_CASE("one bad target leaves nothing hooked") {
  FakeCode code(2);
  HookSet set;
  CHECK_FALSE(set.Install(std::array{A(code), HookRequest{nullptr, reinterpret_cast<void*>(&DetourB), nullptr}}));
  CHECK(code.Call(0) == 1);
  CHECK_FALSE(set.Intact());
}

TEST_CASE("a hook that somebody else changed is found and left alone") {
  FakeCode code(2);
  HookSet set;
  REQUIRE(set.Install(std::array{A(code), B(code)}));
  code.WriteReturn(0, 42);
  CHECK_FALSE(set.Intact());
  set.Remove();
  CHECK(code.Call(0) == 42);
  CHECK(code.Call(1) == 1);
}

TEST_CASE("a second remove is safe") {
  FakeCode code(1);
  HookSet set;
  REQUIRE(set.Install(std::array{A(code)}));
  set.Remove();
  set.Remove();
  CHECK(code.Call(0) == 1);
}
