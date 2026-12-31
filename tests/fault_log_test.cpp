#include "client/fault_log.h"

#include <doctest/doctest.h>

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

TEST_CASE("crashes are logged and always passed on") {
  TempFolder folder(L"fault");
  const auto file = folder.Path() / "client.log";
  Log log(file);
  CHECK(Raise(kReadError));
  CHECK(ReadLines(file).empty());

  WatchFaults(log, {});
  CHECK(Raise(kReadError));
  REQUIRE(ReadLines(file).size() == 1);
  CHECK(ReadLines(file)[0].starts_with("exception code=0xc0000005 at=0x"));
  CHECK(ReadLines(file)[0].ends_with(" access=read address=0x8"));
  // Programs use exceptions for ordinary things too. Those are not logged.
  CHECK(Raise(0xe06d7363));
  CHECK(Raise(0x406d1388));
  CHECK(ReadLines(file).size() == 1);

  // A program that keeps failing does not fill the disk.
  for (int i = 0; i < 50; ++i) CHECK(Raise(kReadError));
  CHECK(ReadLines(file).size() == 8);

  StopWatchingFaults();
  WatchFaults(log, {});
  CHECK(Raise(kReadError));
  CHECK(ReadLines(file).size() == 9);
  StopWatchingFaults();
  CHECK(Raise(kReadError));
  CHECK(ReadLines(file).size() == 9);
}
