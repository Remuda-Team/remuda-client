#include "engine/crash_log.h"

#include <doctest/doctest.h>
#include <windows.h>

#include <string>
#include <vector>

using namespace remuda;

namespace {
std::vector<std::string> g_lines;
int g_value = 0;

__declspec(noinline) void ReadBadAddress() { g_value = *reinterpret_cast<volatile int*>(0x18); }

// Tells if the exception still reaches the handler of the program.
bool Fault() {
  __try {
    ReadBadAddress();
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return true;
  }
  return false;
}
bool UsualException() {
  __try {
    RaiseException(0xE0000001, 0, 0, nullptr);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return true;
  }
  return false;
}

struct Watch {
  Watch() {
    g_lines.clear();
    const auto* image = reinterpret_cast<const std::uint8_t*>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(image + dos->e_lfanew);
    size = nt->OptionalHeader.SizeOfImage;
    CrashLog::Install(image, size, [](std::string_view text) { g_lines.emplace_back(text); });
  }
  ~Watch() { CrashLog::Remove(); }
  std::size_t size;
};
}  // namespace

TEST_CASE("a crash shows its place, its address and its callers, and goes on to the game") {
  Watch watch;
  CHECK(Fault());
  REQUIRE(g_lines.size() == 1);
  CAPTURE(g_lines[0]);
  CHECK(g_lines[0].starts_with("crash code=0xc0000005 at=game+0x"));
  CHECK(g_lines[0].find(" read=0x18 ") != std::string::npos);
  CHECK(g_lines[0].find(" callers=") != std::string::npos);
}

TEST_CASE("usual exceptions are not in the log, and the number of reports has a limit") {
  Watch watch;
  CHECK(UsualException());
  CHECK(g_lines.empty());
  for (int i = 0; i < 10; ++i) CHECK(Fault());
  CHECK(g_lines.size() == static_cast<std::size_t>(CrashLog::kMaxReports));
}

TEST_CASE("after the removal, the log stays silent") {
  { Watch watch; }
  CHECK(Fault());
  CHECK(g_lines.empty());
}
