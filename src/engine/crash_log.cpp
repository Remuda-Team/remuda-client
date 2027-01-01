#include "engine/crash_log.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <format>
#include <span>
#include <string>

namespace remuda {
namespace {
// Remuda does not read this part of the game.
constexpr std::uint64_t kProtectedBegin = 0x1000, kProtectedEnd = 0xfb000;
constexpr std::size_t kMaxCallers = 16;

const std::uint8_t* g_image = nullptr;
std::size_t g_image_size = 0;
CrashLog::Report g_report;
std::atomic<int> g_reports{0};
void* g_handler = nullptr;
thread_local bool t_busy = false;  // a crash in this file must not start a second report

std::string Place(std::uint64_t address) {
  const std::uint64_t offset = address - reinterpret_cast<std::uint64_t>(g_image);
  return offset < g_image_size ? std::format("game+{:#x}", offset) : std::format("{:#x}", address);
}

bool IsProtected(std::uint64_t address) {
  const std::uint64_t offset = address - reinterpret_cast<std::uint64_t>(g_image);
  return offset >= kProtectedBegin && offset < kProtectedEnd && offset < g_image_size;
}

// The stack can be damaged, so this stops at the first address that it cannot read.
std::size_t FindCallers(CONTEXT context, std::span<std::uint64_t> callers) {
  std::size_t count = 0;
  __try {
    while (count < callers.size() && !IsProtected(context.Rip)) {
      DWORD64 module = 0;
      if (auto* function = RtlLookupFunctionEntry(context.Rip, &module, nullptr)) {
        void* data = nullptr;
        DWORD64 frame = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, module, context.Rip, function, &context, &data, &frame, nullptr);
      } else {
        // A function without a record keeps nothing on the stack: its return address is on the top.
        context.Rip = *reinterpret_cast<const DWORD64*>(context.Rsp);
        context.Rsp += sizeof(DWORD64);
      }
      if (context.Rip == 0) break;
      callers[count++] = context.Rip;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
  return count;
}

__declspec(noinline) void Describe(const EXCEPTION_POINTERS& info) {
  const EXCEPTION_RECORD& record = *info.ExceptionRecord;
  const CONTEXT& c = *info.ContextRecord;
  std::string text = std::format("crash code={:#x} at={}", record.ExceptionCode, Place(reinterpret_cast<std::uint64_t>(record.ExceptionAddress)));
  if (record.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record.NumberParameters >= 2) {
    const auto access = record.ExceptionInformation[0];
    text += std::format(" {}={:#x}", access == 0 ? "read" : access == 1 ? "write" : "execute", record.ExceptionInformation[1]);
  }
  text += std::format(" rax={:#x} rcx={:#x} rdx={:#x} rbx={:#x} rsi={:#x} rdi={:#x} r8={:#x} r9={:#x}", c.Rax, c.Rcx, c.Rdx, c.Rbx, c.Rsi, c.Rdi, c.R8, c.R9);
  std::array<std::uint64_t, kMaxCallers> callers{};
  const std::size_t count = FindCallers(c, callers);
  text += " callers=";
  for (std::size_t i = 0; i < count; ++i) text += (i ? "," : "") + Place(callers[i]);
  g_report(text);
}

// Programs use exceptions for usual things too. These codes are almost always faults.
bool IsFault(DWORD code) {
  return code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_ILLEGAL_INSTRUCTION || code == EXCEPTION_INT_DIVIDE_BY_ZERO ||
         code == EXCEPTION_PRIV_INSTRUCTION || code == EXCEPTION_IN_PAGE_ERROR;
}

LONG CALLBACK OnException(EXCEPTION_POINTERS* info) {
  if (t_busy || !IsFault(info->ExceptionRecord->ExceptionCode) || g_reports.fetch_add(1) >= CrashLog::kMaxReports) {
    return EXCEPTION_CONTINUE_SEARCH;
  }
  t_busy = true;
  Describe(*info);
  t_busy = false;
  return EXCEPTION_CONTINUE_SEARCH;
}
}  // namespace

void CrashLog::Install(const std::uint8_t* image, std::size_t image_size, Report report) {
  Remove();
  g_image = image;
  g_image_size = image_size;
  g_report = std::move(report);
  g_reports = 0;
  g_handler = AddVectoredExceptionHandler(0, OnException);  // 0: after the handlers of the game
}

void CrashLog::Remove() {
  if (g_handler) RemoveVectoredExceptionHandler(g_handler);
  g_handler = nullptr;
}

}  // namespace remuda
