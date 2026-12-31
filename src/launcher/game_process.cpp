#include "launcher/game_process.h"

#include <windows.h>

#include <tlhelp32.h>

#include <fstream>
#include <memory>
#include <thread>

namespace remuda {
namespace {

using Clock = std::chrono::steady_clock;
constexpr auto kPoll = std::chrono::milliseconds(50);
constexpr DWORD kLoadTimeoutMs = 30'000;

struct HandleCloser {
  void operator()(HANDLE handle) const { CloseHandle(handle); }
};
using Handle = std::unique_ptr<void, HandleCloser>;

bool SameName(std::wstring_view a, std::wstring_view b) {
  return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(),
                              static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

bool HasEnded(HANDLE process) { return WaitForSingleObject(process, 0) == WAIT_OBJECT_0; }

// A program that refuses to be watched still counts as running.
bool IsRunning(uint32_t pid) {
  Handle process(OpenProcess(SYNCHRONIZE, FALSE, pid));
  if (process) return !HasEnded(process.get());
  return GetLastError() == ERROR_ACCESS_DENIED;
}

Handle OpenClientEvent(const wchar_t* kind, uint32_t pid, DWORD access) {
  const std::wstring name = std::wstring(L"Local\\Remuda") + kind + L"-" + std::to_wstring(pid);
  return Handle(OpenEventW(access, FALSE, name.c_str()));
}

bool IsMainWindow(HWND window) {
  if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER)) return false;
  // The size it has when it is not minimised.
  WINDOWPLACEMENT placement{};
  placement.length = sizeof(placement);
  if (!GetWindowPlacement(window, &placement)) return false;
  const RECT& size = placement.rcNormalPosition;
  return size.right - size.left >= 320 && size.bottom - size.top >= 240;
}

HWND FindMainWindow(uint32_t pid) {
  struct Search {
    uint32_t pid;
    HWND found;
  } search{pid, nullptr};
  EnumWindows(
      [](HWND window, LPARAM parameter) -> BOOL {
        auto& wanted = *reinterpret_cast<Search*>(parameter);
        DWORD owner = 0;
        GetWindowThreadProcessId(window, &owner);
        if (owner == wanted.pid && IsMainWindow(window)) wanted.found = window;
        return wanted.found == nullptr;
      },
      reinterpret_cast<LPARAM>(&search));
  return search.found;
}

std::wstring Describe(HWND window) {
  wchar_t title[256] = {};
  wchar_t type[256] = {};
  GetWindowTextW(window, title, static_cast<int>(std::size(title)));
  GetClassNameW(window, type, static_cast<int>(std::size(type)));
  return std::wstring(title) + L" [" + type + L"]";
}

// Why a step on the game failed. A program that is closing refuses access too.
LoadResult Reason(HANDLE process, DWORD error) {
  if (HasEnded(process)) return LoadResult::ProcessEnded;
  return error == ERROR_ACCESS_DENIED ? LoadResult::AccessDenied : LoadResult::Failed;
}

}  // namespace

std::vector<uint32_t> FindProcesses(std::wstring_view exeName) {
  std::vector<uint32_t> pids;
  const HANDLE raw = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (raw == INVALID_HANDLE_VALUE) return pids;
  Handle snapshot(raw);
  PROCESSENTRY32W entry{};
  entry.dwSize = sizeof(entry);
  for (BOOL ok = Process32FirstW(raw, &entry); ok; ok = Process32NextW(raw, &entry)) {
    if (SameName(entry.szExeFile, exeName)) pids.push_back(entry.th32ProcessID);
  }
  return pids;
}

std::optional<std::filesystem::path> ProgramPath(uint32_t pid) {
  Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
  if (!process) return std::nullopt;
  std::wstring path(32768, L'\0');
  DWORD size = static_cast<DWORD>(path.size());
  if (!QueryFullProcessImageNameW(process.get(), 0, path.data(), &size)) return std::nullopt;
  path.resize(size);
  return path;
}

std::optional<std::wstring> WaitForMainWindow(uint32_t pid, std::chrono::milliseconds timeout,
                                              std::chrono::milliseconds steady) {
  const auto end = Clock::now() + timeout;
  HWND current = nullptr;
  auto since = Clock::now();
  while (IsRunning(pid)) {
    DWORD owner = 0;
    const bool same = current && GetWindowThreadProcessId(current, &owner) && owner == pid &&
                      IsMainWindow(current);
    if (!same) {
      current = FindMainWindow(pid);
      since = Clock::now();
    }
    if (current && Clock::now() - since >= steady) return Describe(current);
    if (Clock::now() >= end) return std::nullopt;
    std::this_thread::sleep_for(kPoll);
  }
  return std::nullopt;
}

std::vector<std::wstring> OtherMods(const std::filesystem::path& gameFolder) {
  std::vector<std::wstring> mods;
  std::error_code error;
  for (std::filesystem::directory_iterator it(gameFolder, error), end; !error && it != end;
       it.increment(error)) {
    const auto name = it->path().filename();
    if (SameName(name.native(), L"dinput8.dll") ||
        SameName(name.extension().native(), L".asi")) {
      mods.push_back(name.wstring());
    }
  }
  return mods;
}

LoadResult LoadClient(uint32_t pid, const std::filesystem::path& dll) {
  std::error_code error;
  const auto path = std::filesystem::absolute(dll, error).wstring();
  if (error || !std::filesystem::is_regular_file(path, error)) return LoadResult::Failed;

  // The rights that starting a thread in another program needs, and no more.
  Handle process(OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                                 PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ |
                                 SYNCHRONIZE,
                             FALSE, pid));
  if (!process) {
    switch (GetLastError()) {
      case ERROR_ACCESS_DENIED: return LoadResult::AccessDenied;
      case ERROR_INVALID_PARAMETER: return LoadResult::ProcessEnded;
      default: return LoadResult::Failed;
    }
  }
  if (HasEnded(process.get())) return LoadResult::ProcessEnded;
  if (OpenClientEvent(L"Ready", pid, SYNCHRONIZE)) return LoadResult::AlreadyLoaded;

  const size_t size = (path.size() + 1) * sizeof(wchar_t);
  void* remote = VirtualAllocEx(process.get(), nullptr, size, MEM_COMMIT | MEM_RESERVE,
                                PAGE_READWRITE);
  if (!remote) return Reason(process.get(), GetLastError());
  const auto release = [&] { VirtualFreeEx(process.get(), remote, 0, MEM_RELEASE); };

  if (!WriteProcessMemory(process.get(), remote, path.c_str(), size, nullptr)) {
    const DWORD code = GetLastError();
    release();
    return Reason(process.get(), code);
  }

  // kernel32.dll has the same address in every program until Windows restarts.
  const auto loadLibrary = reinterpret_cast<LPTHREAD_START_ROUTINE>(reinterpret_cast<void*>(
      GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW")));
  Handle thread(
      CreateRemoteThread(process.get(), nullptr, 0, loadLibrary, remote, 0, nullptr));
  if (!thread) {
    const DWORD code = GetLastError();
    release();
    return Reason(process.get(), code);
  }

  const HANDLE either[] = {thread.get(), process.get()};
  const DWORD waited = WaitForMultipleObjects(2, either, FALSE, kLoadTimeoutMs);
  if (HasEnded(process.get())) return LoadResult::ProcessEnded;
  // The thread may still be reading the path, so leave the memory alone.
  if (waited != WAIT_OBJECT_0) return LoadResult::TimedOut;
  release();

  DWORD module = 0;
  GetExitCodeThread(thread.get(), &module);
  return module != 0 ? LoadResult::Loaded : LoadResult::Failed;
}

ClientAnswer WaitForClient(uint32_t pid, const std::filesystem::path& dll,
                           std::chrono::milliseconds timeout) {
  const auto end = Clock::now() + timeout;
  for (;;) {
    if (!IsRunning(pid)) return ClientAnswer::ProcessEnded;
    const Handle ready = OpenClientEvent(L"Ready", pid, SYNCHRONIZE);
    if (ready && WaitForSingleObject(ready.get(), 0) == WAIT_OBJECT_0) break;
    if (Clock::now() >= end) return ClientAnswer::NoAnswer;
    std::this_thread::sleep_for(kPoll);
  }

  std::ifstream log(dll.parent_path() / L"logs" / (L"client-" + std::to_wstring(pid) + L".log"));
  if (!log) return ClientAnswer::NoLog;
  ClientAnswer answer = ClientAnswer::Failed;
  for (std::string line; std::getline(log, line);) {
    if (line.starts_with("start ")) answer = ClientAnswer::Started;
    if (line.starts_with("refused sites=")) answer = ClientAnswer::WrongVersion;
    if (line.starts_with("stop ")) answer = ClientAnswer::Failed;
    if (line.starts_with("HOOK_CHANGED")) return ClientAnswer::HooksChanged;
  }
  return answer;
}

namespace {
bool SetClientEvent(const wchar_t* name, uint32_t pid) {
  const Handle event = OpenClientEvent(name, pid, EVENT_MODIFY_STATE);
  return event && SetEvent(event.get());
}
}  // namespace

bool StopClient(uint32_t pid) { return SetClientEvent(L"Stop", pid); }

bool AskToHost(uint32_t pid) { return SetClientEvent(L"Host", pid); }

}  // namespace remuda
