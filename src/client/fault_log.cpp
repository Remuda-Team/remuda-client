#include "client/fault_log.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <utility>

#include "client/game_memory.h"

namespace remuda {
namespace {

constexpr int kMaxFaults = 8;

std::atomic<HANDLE> logFile = INVALID_HANDLE_VALUE;
std::atomic<const uint8_t*> imageStart;
std::atomic<size_t> imageSize;
std::atomic<int> faults;
std::atomic<bool> logDetails;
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

void AppendPlace(FaultText& text, uint64_t place, std::span<const uint8_t> image) {
  const auto start = reinterpret_cast<uint64_t>(image.data());
  if (place >= start && place - start < image.size()) {
    Append(text, "game+");
    AppendHex(text, place - start);
  } else {
    AppendHex(text, place);
  }
}

std::array<std::pair<std::string_view, uint64_t>, 15> Registers(const CONTEXT& context) {
  return {{{"rax", context.Rax},
           {"rcx", context.Rcx},
           {"rdx", context.Rdx},
           {"rbx", context.Rbx},
           {"rbp", context.Rbp},
           {"rsi", context.Rsi},
           {"rdi", context.Rdi},
           {"r8", context.R8},
           {"r9", context.R9},
           {"r10", context.R10},
           {"r11", context.R11},
           {"r12", context.R12},
           {"r13", context.R13},
           {"r14", context.R14},
           {"r15", context.R15}}};
}

bool Scrambled(uint64_t place, std::span<const uint8_t> image) {
  const uint64_t offset = place - reinterpret_cast<uint64_t>(image.data());
  return !image.empty() && offset >= kScrambledBegin && offset < kScrambledEnd;
}

// Follows the chain of calls outwards, on a copy of the registers. Windows reads the code of a
// function to find its caller, so it stops at the scrambled part of the game. The stack may be
// damaged, so it also stops at the first thing that cannot be read. That is one more exception, which
// other handlers in the game may see: a reason to use this only for finding a fault.
size_t FindCalls(CONTEXT context, std::span<const uint8_t> image, std::span<uint64_t> calls) {
  size_t count = 0;
  __try {
    while (count < calls.size() && context.Rip != 0) {
      calls[count++] = context.Rip;
      if (Scrambled(context.Rip, image)) break;
      DWORD64 module = 0;
      if (auto* function = RtlLookupFunctionEntry(context.Rip, &module, nullptr)) {
        void* data = nullptr;
        DWORD64 frame = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, module, context.Rip, function, &context, &data, &frame,
                         nullptr);
      } else {
        // A function that changes nothing on the stack: the way back is on top of it.
        context.Rip = *reinterpret_cast<const DWORD64*>(context.Rsp);
        context.Rsp += sizeof(DWORD64);
      }
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
  return count;
}

// Set while this thread is describing a crash, so that a crash in here is not described too.
thread_local bool describing = false;

// Programs also use exceptions for ordinary things, such as C++ errors and thread names. A full
// stack is a crash too, but it leaves no room to describe it.
bool UsuallyACrash(DWORD code) {
  switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_IN_PAGE_ERROR:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return true;
  }
  return false;
}

// Needs a lot of the stack, so it is kept out of OnException, which runs for every exception.
__declspec(noinline) void Describe(HANDLE file, const EXCEPTION_POINTERS& info) {
  const std::span<const uint8_t> image(imageStart.load(), imageSize);
  WriteLine(file, FormatFault(*info.ExceptionRecord, image).Text());
  if (!logDetails) return;
  WriteLine(file, FormatRegisters(*info.ContextRecord).Text());
  uint64_t calls[kMaxCalls];
  const size_t count = FindCalls(*info.ContextRecord, image, calls);
  WriteLine(file, FormatCalls({calls, count}, image).Text());
  for (const auto& [name, value] : Registers(*info.ContextRecord)) {
    const FaultText memory = FormatMemory(name, value, image);
    if (memory.size != 0) WriteLine(file, memory.Text());
  }
}

LONG CALLBACK OnException(EXCEPTION_POINTERS* info) {
  const HANDLE file = logFile;
  if (file == INVALID_HANDLE_VALUE || describing ||
      !UsuallyACrash(info->ExceptionRecord->ExceptionCode) || faults.fetch_add(1) >= kMaxFaults) {
    return EXCEPTION_CONTINUE_SEARCH;
  }
  describing = true;
  Describe(file, *info);
  describing = false;
  return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

FaultText FormatFault(const EXCEPTION_RECORD& record, std::span<const uint8_t> image) {
  FaultText text;
  Append(text, "exception code=");
  AppendHex(text, record.ExceptionCode);
  Append(text, " at=");
  AppendPlace(text, reinterpret_cast<uint64_t>(record.ExceptionAddress), image);
  if (record.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record.NumberParameters >= 2) {
    const ULONG_PTR access = record.ExceptionInformation[0];
    Append(text, access == 0 ? " access=read" : access == 1 ? " access=write" : " access=execute");
    Append(text, " address=");
    AppendHex(text, record.ExceptionInformation[1]);
  }
  return text;
}

FaultText FormatRegisters(const CONTEXT& context) {
  FaultText text;
  Append(text, "registers");
  for (const auto& [name, value] : Registers(context)) {
    Append(text, " ");
    Append(text, name);
    Append(text, "=");
    AppendHex(text, value);
  }
  return text;
}

FaultText FormatCalls(std::span<const uint64_t> calls, std::span<const uint8_t> image) {
  FaultText text;
  Append(text, "calls");
  for (const uint64_t call : calls) {
    Append(text, " ");
    AppendPlace(text, call, image);
  }
  return text;
}

FaultText FormatMemory(std::string_view name, uint64_t place, std::span<const uint8_t> image) {
  constexpr uint64_t kBefore = 64;
  uint64_t values[16] = {};
  const uint64_t from = (place & ~uint64_t{7}) - kBefore;
  const auto start = reinterpret_cast<uint64_t>(image.data());
  FaultText text;
  // Too close to the start or the end of all addresses, or in reach of the program itself.
  if (place < 0x10000 || from + sizeof(values) < from ||
      (from + sizeof(values) > start && from < start + image.size()) || !SafeRead(from, values)) {
    return text;
  }
  Append(text, "memory ");
  Append(text, name);
  Append(text, " from=");
  AppendHex(text, from);
  for (const uint64_t value : values) {
    Append(text, " ");
    AppendPlace(text, value, image);
  }
  return text;
}

void WatchFaults(const Log& log, std::span<const uint8_t> image, bool details) {
  StopWatchingFaults();
  imageStart = image.data();
  imageSize = image.size();
  faults = 0;
  logDetails = details;
  logFile = log.File();
  // Last among handlers of this kind. It still runs before the `__try` blocks in the game, so an
  // exception in the log is not always a crash.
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
