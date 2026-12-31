#include "client/fault_log.h"

#include <doctest/doctest.h>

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
        "registers rax=0x1 rcx=0x2 rdx=0x3 r8=0x4 r9=0x5 r10=0x6 r11=0xab");
}

TEST_CASE("crashes are logged and always passed on") {
  TempFolder folder(L"fault");
  const auto file = folder.Path() / "client.log";
  Log log(file);
  CHECK(Raise(kReadError));
  CHECK(ReadLines(file).empty());

  WatchFaults(log, {});
  CHECK(Raise(kReadError));
  auto lines = ReadLines(file);
  REQUIRE(lines.size() == 3);
  CHECK(lines[0].starts_with("exception code=0xc0000005 at=0x"));
  CHECK(lines[0].ends_with(" access=read address=0x8"));
  CHECK(lines[1].starts_with("registers rax="));
  // The test program itself is in the list: it called the function that crashed.
  const auto program = reinterpret_cast<uint64_t>(GetModuleHandleW(nullptr));
  CHECK(lines[2].starts_with("calls 0x"));
  bool found = false;
  std::istringstream calls(lines[2].substr(6));
  for (std::string call; calls >> call;) {
    const uint64_t place = std::stoull(call, nullptr, 16);
    found = found || (place > program && place < program + 0x1000000);
  }
  CHECK(found);
  // Programs use exceptions for ordinary things too. Those are not logged.
  CHECK(Raise(0xe06d7363));
  CHECK(Raise(0x406d1388));
  CHECK(ReadLines(file).size() == 3);

  // A program that keeps failing does not fill the disk.
  for (int i = 0; i < 50; ++i) CHECK(Raise(kReadError));
  CHECK(ReadLines(file).size() == 24);

  StopWatchingFaults();
  WatchFaults(log, {});
  CHECK(Raise(kReadError));
  CHECK(ReadLines(file).size() == 27);
  StopWatchingFaults();
  CHECK(Raise(kReadError));
  CHECK(ReadLines(file).size() == 27);
}
