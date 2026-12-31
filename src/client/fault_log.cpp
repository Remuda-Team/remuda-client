#include "client/fault_log.h"

#include <algorithm>
#include <atomic>

namespace remuda {
namespace {

constexpr int kMaxFaults = 8;

std::atomic<HANDLE> logFile = INVALID_HANDLE_VALUE;
std::atomic<const uint8_t*> imageStart;
std::atomic<size_t> imageSize;
std::atomic<int> faults;
void* handler;

void Append(FaultText& text, std::string_view part) {
  const size_t size = std::min(part.size(), sizeof(text.buffer) - text.size);
  part.copy(text.buffer + text.size, size);
  text.size += size;
}

void AppendHex(FaultText& text, uint64_t value) {
  char digits[16];
  size_t first = sizeof(digits);
  do {
    digits[--first] = "0123456789abcdef"[value & 0xf];
    value >>= 4;
  } while (value != 0);
  Append(text, "0x");
  Append(text, {digits + first, sizeof(digits) - first});
}

// Programs also use exceptions for ordinary things, such as C++ errors and thread names.
bool UsuallyACrash(DWORD code) {
  switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_IN_PAGE_ERROR:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_STACK_OVERFLOW: return true;
  }
  return false;
}

LONG CALLBACK OnException(EXCEPTION_POINTERS* info) {
  const HANDLE file = logFile;
  if (file != INVALID_HANDLE_VALUE && UsuallyACrash(info->ExceptionRecord->ExceptionCode) &&
      faults.fetch_add(1) < kMaxFaults) {
    WriteLine(file, FormatFault(*info->ExceptionRecord, {imageStart.load(), imageSize}).Text());
  }
  return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

FaultText FormatFault(const EXCEPTION_RECORD& record, std::span<const uint8_t> image) {
  FaultText text;
  Append(text, "exception code=");
  AppendHex(text, record.ExceptionCode);
  Append(text, " at=");
  const auto place = reinterpret_cast<uint64_t>(record.ExceptionAddress);
  const auto start = reinterpret_cast<uint64_t>(image.data());
  if (place >= start && place - start < image.size()) {
    Append(text, "game+");
    AppendHex(text, place - start);
  } else {
    AppendHex(text, place);
  }
  if (record.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record.NumberParameters >= 2) {
    const ULONG_PTR access = record.ExceptionInformation[0];
    Append(text, access == 0 ? " access=read" : access == 1 ? " access=write" : " access=execute");
    Append(text, " address=");
    AppendHex(text, record.ExceptionInformation[1]);
  }
  return text;
}

void WatchFaults(const Log& log, std::span<const uint8_t> image) {
  StopWatchingFaults();
  imageStart = image.data();
  imageSize = image.size();
  faults = 0;
  logFile = log.File();
  // Last in line, so whatever the game's own handlers deal with never gets here.
  handler = AddVectoredExceptionHandler(0, OnException);
}

void StopWatchingFaults() {
  logFile = INVALID_HANDLE_VALUE;
  if (handler) RemoveVectoredExceptionHandler(handler);
  handler = nullptr;
}

void LogGameExit() {
  const HANDLE file = logFile;
  if (file != INVALID_HANDLE_VALUE) WriteLine(file, "game exit");
}

}  // namespace remuda
