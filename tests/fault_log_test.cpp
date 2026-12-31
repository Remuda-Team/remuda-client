#include "client/fault_log.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <format>
#include <iterator>
#include <sstream>

#include "support.h"

using namespace remuda;

namespace {

constexpr DWORD kReadError = EXCEPTION_ACCESS_VIOLATION;

// Raises an exception and tells whether it still reached the program's own handler.
bool Raise(DWORD code, ULONG_PTR access = 0, ULONG_PTR address = 8) {
  const ULONG_PTR details[] = {access, address};
  __try {
    RaiseException(code, 0, 2, details);
  } __except (GetExceptionCode() == code ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
    return true;
  }
  return false;
}

EXCEPTION_RECORD At(const void* place, DWORD code, ULONG_PTR access, ULONG_PTR address) {
  EXCEPTION_RECORD record{};
  record.ExceptionCode = code;
  record.ExceptionAddress = const_cast<void*>(place);
  record.NumberParameters = 2;
  record.ExceptionInformation[0] = access;
  record.ExceptionInformation[1] = address;
  return record;
}

size_t CrashesIn(const std::filesystem::path& file) {
  const auto lines = ReadLines(file);
  return std::count_if(lines.begin(), lines.end(),
                       [](const std::string& line) { return line.starts_with("exception "); });
}

}  // namespace

TEST_CASE("a crash is described by its kind and its place in the game") {
  std::vector<uint8_t> image(0x100);
  const auto text = [&](const EXCEPTION_RECORD& record) {
    return std::string(FormatFault(record, image).Text());
  };
  CHECK(text(At(image.data() + 0x42, kReadError, 0, 8)) ==
        "exception code=0xc0000005 at=game+0x42 access=read address=0x8");
  CHECK(text(At(image.data(), kReadError, 1, 0x10)) ==
        "exception code=0xc0000005 at=game+0x0 access=write address=0x10");
  CHECK(text(At(image.data(), kReadError, 8, 0x10)) ==
        "exception code=0xc0000005 at=game+0x0 access=execute address=0x10");
  CHECK(text(At(image.data() + 0xff, EXCEPTION_ILLEGAL_INSTRUCTION, 0, 0)) ==
        "exception code=0xc000001d at=game+0xff");
  CHECK(text(At(reinterpret_cast<void*>(0x1234), EXCEPTION_ILLEGAL_INSTRUCTION, 0, 0)) ==
        "exception code=0xc000001d at=0x1234");
}

TEST_CASE("the calls that led to a crash are listed by their place in the game") {
  std::vector<uint8_t> image(0x100);
  const auto start = reinterpret_cast<uint64_t>(image.data());
  const uint64_t calls[] = {start + 0x10, 0x1234, start + 0xff};
  CHECK(FormatCalls(calls, image).Text() == "calls game+0x10 0x1234 game+0xff");
  CHECK(FormatCalls({}, image).Text() == "calls");
  // The longest list still fits in one line.
  const std::vector<uint64_t> many(kMaxCalls, 0x7fffffffffff);
  CHECK(FormatCalls(many, image).Text().ends_with(" 0x7fffffffffff"));

  CONTEXT context{};
  context.Rax = 1;
  context.Rcx = 2;
  context.Rdx = 3;
  context.R8 = 4;
  context.R9 = 5;
  context.R10 = 6;
  context.R11 = 0xab;
  CHECK(FormatRegisters(context).Text() ==
        "registers rax=0x1 rcx=0x2 rdx=0x3 rbx=0x0 rbp=0x0 rsi=0x0 rdi=0x0 r8=0x4 r9=0x5 "
        "r10=0x6 r11=0xab r12=0x0 r13=0x0 r14=0x0 r15=0x0");
}

TEST_CASE("the memory around a register is described, except the game's own") {
  alignas(16) uint64_t memory[16] = {};
  std::vector<uint8_t> image(0x100);
  const auto start = reinterpret_cast<uint64_t>(image.data());
  const auto middle = reinterpret_cast<uint64_t>(&memory[8]);
  memory[0] = 0xa;
  memory[7] = start + 0x20;
  memory[8] = 0x7ff600000000;
  memory[15] = 0xb;
  const std::string text(FormatMemory("r11", middle + 3, image).Text());
  CHECK(text == std::format("memory r11 from={:#x} 0xa 0x0 0x0 0x0 0x0 0x0 0x0 game+0x20 "
                            "0x7ff600000000 0x0 0x0 0x0 0x0 0x0 0x0 0xb",
                            middle - 64));
  // Nothing in the program itself is read, and an address that leads nowhere is left out.
  CHECK(FormatMemory("rax", start + 0x10, image).Text().empty());
  CHECK(FormatMemory("rax", 0, {}).Text().empty());
  CHECK(FormatMemory("rax", 0x10, {}).Text().empty());
  CHECK(FormatMemory("rax", ~uint64_t{0}, {}).Text().empty());
  // The longest line is still whole.
  std::fill(std::begin(memory), std::end(memory), ~uint64_t{0});
  CHECK(FormatMemory("r11", middle, {}).Text().ends_with(" 0xffffffffffffffff"));
}

TEST_CASE("crashes are logged and always passed on") {
  TempFolder folder(L"fault");
  const auto file = folder.Path() / "client.log";
  Log log(file);
  CHECK(Raise(kReadError));
  CHECK(ReadLines(file).empty());

  WatchFaults(log, {});
  CHECK(Raise(kReadError));
  // One line and nothing more: the rest may hold private things.
  const auto lines = ReadLines(file);
  REQUIRE(lines.size() == 1);
  CHECK(lines[0].starts_with("exception code=0xc0000005 at=0x"));
  CHECK(lines[0].ends_with(" access=read address=0x8"));
  // There is no room left to describe a full stack.
  CHECK(Raise(EXCEPTION_STACK_OVERFLOW));
  CHECK(CrashesIn(file) == 1);
  // Programs use exceptions for ordinary things too. Those are not logged.
  CHECK(Raise(0xe06d7363));
  CHECK(Raise(0x406d1388));
  CHECK(CrashesIn(file) == 1);

  // A program that keeps failing does not fill the disk.
  for (int i = 0; i < 50; ++i) CHECK(Raise(kReadError));
  CHECK(CrashesIn(file) == 8);

  StopWatchingFaults();
  WatchFaults(log, {});
  CHECK(Raise(kReadError));
  CHECK(CrashesIn(file) == 9);
  StopWatchingFaults();
  CHECK(Raise(kReadError));
  CHECK(CrashesIn(file) == 9);
}

// The places in a line of calls.
std::vector<std::string> Calls(const std::string& line) {
  REQUIRE(line.starts_with("calls "));
  std::istringstream text(line.substr(6));
  return {std::istream_iterator<std::string>(text), {}};
}

TEST_CASE("details are logged when asked for") {
  TempFolder folder(L"fault-details");
  const auto file = folder.Path() / "client.log";
  Log log(file);
  WatchFaults(log, {}, true);
  CHECK(Raise(kReadError));
  StopWatchingFaults();
  const auto lines = ReadLines(file);
  // At least one register leads to memory, such as the details of the exception.
  REQUIRE(lines.size() > 3);
  CHECK(lines[1].starts_with("registers rax="));
  for (size_t i = 3; i < lines.size(); ++i) CHECK(lines[i].starts_with("memory r"));
  // The test program itself is in the list: it called the function that crashed.
  const auto program = reinterpret_cast<uint64_t>(GetModuleHandleW(nullptr));
  uint64_t inside = 0;
  for (const auto& call : Calls(lines[2])) {
    const uint64_t place = std::stoull(call, nullptr, 16);
    if (inside == 0 && place > program && place < program + 0x1000000) inside = place;
  }
  REQUIRE(inside != 0);

  // Going on from a function means reading its code. That is not done in the scrambled part of the
  // game, so such a function is the last one in the list.
  const auto* const start = reinterpret_cast<const uint8_t*>(inside) - 0x2000;
  WatchFaults(log, {start, 0x100000}, true);
  CHECK(Raise(kReadError));
  StopWatchingFaults();
  const auto again = ReadLines(file);
  REQUIRE(again.size() > lines.size() + 2);
  const auto calls = Calls(again[lines.size() + 2]);
  CHECK(calls.back().starts_with("game+0x2"));
  CHECK(std::count_if(calls.begin(), calls.end(), [](const std::string& call) {
          return call.starts_with("game+");
        }) == 1);
}
