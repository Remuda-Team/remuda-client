#include "launcher/launcher.h"

#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <optional>
#include <thread>

#include "module/module.h"
#include "module/module_state.h"

namespace remuda {
namespace {
using Clock = std::chrono::steady_clock;
constexpr auto kPoll = std::chrono::milliseconds(100);

class Handle {
 public:
  explicit Handle(HANDLE handle) : handle_(handle == INVALID_HANDLE_VALUE ? nullptr : handle) {}
  ~Handle() {
    if (handle_) CloseHandle(handle_);
  }
  Handle(const Handle&) = delete;
  Handle& operator=(const Handle&) = delete;
  explicit operator bool() const { return handle_ != nullptr; }
  HANDLE get() const { return handle_; }

 private:
  HANDLE handle_;
};

bool SameName(std::wstring_view a, std::wstring_view b) {
  return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

std::string Utf8(std::wstring_view text) {
  const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
  std::string result(static_cast<std::size_t>(size), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
  return result;
}

bool HasEnded(HANDLE process) { return WaitForSingleObject(process, 0) == WAIT_OBJECT_0; }

std::optional<std::filesystem::path> ProcessPath(HANDLE process) {
  std::wstring path(32768, L'\0');
  auto size = static_cast<DWORD>(path.size());
  if (!QueryFullProcessImageNameW(process, 0, path.data(), &size)) return std::nullopt;
  path.resize(size);
  return path;
}

bool HasModule(std::uint32_t process_id, const std::wstring& name) {
  HANDLE raw = INVALID_HANDLE_VALUE;
  // Windows gives ERROR_BAD_LENGTH while the program loads other modules. Try again.
  for (int i = 0; i < 20 && raw == INVALID_HANDLE_VALUE; ++i) {
    raw = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, process_id);
    if (raw == INVALID_HANDLE_VALUE) {
      if (GetLastError() != ERROR_BAD_LENGTH) return false;
      std::this_thread::sleep_for(kPoll / 10);
    }
  }
  const Handle snapshot(raw);
  MODULEENTRY32W entry{};
  entry.dwSize = sizeof entry;
  for (BOOL more = snapshot && Module32FirstW(snapshot.get(), &entry); more; more = Module32NextW(snapshot.get(), &entry)) {
    if (SameName(entry.szModule, name)) return true;
  }
  return false;
}

struct WindowSearch {
  DWORD process_id;
  bool found;
};
BOOL CALLBACK FindWindowOfProcess(HWND window, LPARAM parameter) {
  auto& search = *reinterpret_cast<WindowSearch*>(parameter);
  DWORD process_id = 0;
  GetWindowThreadProcessId(window, &process_id);
  search.found = process_id == search.process_id && IsWindowVisible(window);
  return !search.found;
}

constexpr std::string_view kCannotSave = "The game cannot save until you restart it.\n";

ExitCode Say(std::ostream& out, ExitCode code, std::string_view text) {
  out << text << '\n';
  return code;
}
ExitCode GameClosed(std::ostream& out) { return Say(out, kGameClosed, "The game closed before Remuda could load."); }
ExitCode Unsupported(std::ostream& out) {
  return Say(out, kUnsupportedBuild, "This version of the game is not supported. Remuda did not load.");
}
ExitCode AccessDenied(std::ostream& out) { return Say(out, kAccessDenied, "Windows refused access to the game. Remuda did not load."); }

// The module can still start later, so the player must not trust a save.
ExitCode NotSure(std::ostream& out) {
  return Say(out, kNotLoaded, "Remuda did not answer. Restart the game before you save.");
}

// Waits for the module, and reads its state.
ExitCode ReportModule(HANDLE process, std::uint32_t process_id, const LauncherOptions& options, std::ostream& out) {
  const Handle ready(CreateEventW(nullptr, TRUE, FALSE, ReadyEventName(process_id).c_str()));
  if (!ready) return NotSure(out);
  const HANDLE waits[] = {ready.get(), process};
  const DWORD result = WaitForMultipleObjects(2, waits, FALSE, static_cast<DWORD>(options.ready_timeout.count()));
  if (HasEnded(process)) return GameClosed(out);
  const ModuleReport report = ReadModuleState(process_id);
  if (result != WAIT_OBJECT_0 || !report.known) return NotSure(out);

  if (report.status == ModuleStatus::RefusedBuild) return Unsupported(out);
  if (report.status == ModuleStatus::Running && report.saves_guarded) {
    return Say(out, kLoaded, "Remuda is loaded. The game cannot save until you restart it.");
  }
  Say(out, kNotLoaded, "Remuda could not load. See the log.");
  if (report.saves_guarded) out << kCannotSave;
  return kNotLoaded;
}

std::string_view ProblemText(StartProblem problem) {
  switch (problem) {
    case StartProblem::ServerNoAnswer: return "The server did not answer. Close the game and try again.";
    case StartProblem::ServerFull: return "The server is full. Close the game and try again later.";
    case StartProblem::ServerVersion: return "The server uses another version of Remuda. Close the game and update Remuda.";
    case StartProblem::ServerName: return "Another player on the server uses this name. Close the game and select another name.";
    case StartProblem::ServerLost: return "The connection to the server ended. Close the game and try again.";
    default: return "The world did not start. Close the game and try again.";
  }
}

// Follows the start until the player is in the world.
ExitCode FollowStart(HANDLE process, std::uint32_t process_id, const LauncherOptions& options, std::ostream& out) {
  const auto end = Clock::now() + options.world_timeout;
  for (StartStage last = StartStage::None; Clock::now() < end; std::this_thread::sleep_for(kPoll)) {
    if (HasEnded(process)) return Say(out, kGameClosed, "The game closed.");
    const ModuleReport report = ReadModuleState(process_id);
    if (report.status != ModuleStatus::Running) return Say(out, kStartFailed, "Remuda stopped in the game.");
    if (report.stage == last) continue;
    last = report.stage;
    switch (report.stage) {
      case StartStage::None: break;
      case StartStage::Intro: options.on_stage(LaunchStage::Intro); break;
      case StartStage::World: options.on_stage(LaunchStage::World); break;
      case StartStage::Session: options.on_stage(LaunchStage::Session); break;
      case StartStage::InWorld: options.on_stage(LaunchStage::InWorld); return kLoaded;
      case StartStage::Failed: return Say(out, kStartFailed, ProblemText(report.problem));
    }
  }
  return Say(out, kStartFailed, "The world took too long to start. Close the game and try again.");
}
}  // namespace

const char* Name(LaunchStage stage) {
  switch (stage) {
    case LaunchStage::Server: return "server";
    case LaunchStage::Game: return "game";
    case LaunchStage::Module: return "module";
    case LaunchStage::Intro: return "intro";
    case LaunchStage::World: return "world";
    case LaunchStage::Session: return "session";
    case LaunchStage::InWorld: return "in_world";
  }
  return "unknown";
}

std::vector<std::uint32_t> FindProcesses(std::wstring_view exe_name) {
  std::vector<std::uint32_t> ids;
  const Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
  PROCESSENTRY32W entry{};
  entry.dwSize = sizeof entry;
  for (BOOL more = snapshot && Process32FirstW(snapshot.get(), &entry); more; more = Process32NextW(snapshot.get(), &entry)) {
    if (SameName(entry.szExeFile, exe_name)) ids.push_back(entry.th32ProcessID);
  }
  return ids;
}

WindowResult WaitForVisibleWindow(std::uint32_t process_id, std::chrono::milliseconds timeout) {
  const Handle process(OpenProcess(SYNCHRONIZE, FALSE, process_id));
  if (!process) return WindowResult::ProcessEnded;
  const auto end = Clock::now() + timeout;
  while (true) {
    WindowSearch search{process_id, false};
    EnumWindows(FindWindowOfProcess, reinterpret_cast<LPARAM>(&search));
    if (HasEnded(process.get())) return WindowResult::ProcessEnded;
    if (search.found) return WindowResult::Visible;
    if (Clock::now() >= end) return WindowResult::TimedOut;
    std::this_thread::sleep_for(kPoll);
  }
}

std::vector<std::wstring> OtherMods(const std::filesystem::path& game_folder) {
  std::vector<std::wstring> names;
  std::error_code error;
  for (std::filesystem::directory_iterator it(game_folder, error), end; !error && it != end; it.increment(error)) {
    const auto file = it->path().filename();
    if (SameName(file.wstring(), L"dinput8.dll") || SameName(file.extension().wstring(), L".asi")) names.push_back(file.wstring());
  }
  return names;
}

LoadResult LoadModule(std::uint32_t process_id, const std::filesystem::path& dll) {
  const Handle process(OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE |
                                       PROCESS_VM_READ | SYNCHRONIZE,
                                   FALSE, process_id));
  if (!process) return GetLastError() == ERROR_ACCESS_DENIED ? LoadResult::AccessDenied : LoadResult::ProcessEnded;
  if (HasEnded(process.get())) return LoadResult::ProcessEnded;
  const std::wstring name = dll.filename().wstring();
  if (HasModule(process_id, name)) return LoadResult::AlreadyLoaded;

  const auto failed = [&] {
    const DWORD error = GetLastError();
    if (HasEnded(process.get())) return LoadResult::ProcessEnded;
    return error == ERROR_ACCESS_DENIED ? LoadResult::AccessDenied : LoadResult::Failed;
  };
  const std::wstring path = dll.wstring();
  const std::size_t bytes = (path.size() + 1) * sizeof(wchar_t);
  void* remote = VirtualAllocEx(process.get(), nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!remote) return failed();
  if (!WriteProcessMemory(process.get(), remote, path.c_str(), bytes, nullptr)) {
    const LoadResult result = failed();
    VirtualFreeEx(process.get(), remote, 0, MEM_RELEASE);
    return result;
  }
  // kernel32.dll has the same address in each program.
  const auto load_library = reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"));
  const Handle thread(CreateRemoteThread(process.get(), nullptr, 0, load_library, remote, 0, nullptr));
  if (!thread) {
    const LoadResult result = failed();
    VirtualFreeEx(process.get(), remote, 0, MEM_RELEASE);
    return result;
  }
  const HANDLE waits[] = {thread.get(), process.get()};
  const DWORD waited = WaitForMultipleObjects(2, waits, FALSE, 30'000);
  if (HasEnded(process.get())) return LoadResult::ProcessEnded;
  // After a time limit the thread can still read the path, so the memory stays.
  if (waited != WAIT_OBJECT_0) return LoadResult::TimedOut;
  VirtualFreeEx(process.get(), remote, 0, MEM_RELEASE);
  return HasModule(process_id, name) ? LoadResult::Loaded : LoadResult::Failed;
}

ExitCode Launch(const LauncherOptions& options, std::ostream& out) {
  const auto stage = [&](LaunchStage next) {
    if (options.on_stage) options.on_stage(next);
  };
  StartOptions start_options = options.start;
  if (!options.server.empty()) {
    stage(LaunchStage::Server);
    const ServerAnswer answer = AskServer(options.server);
    if (!answer.problem.empty()) return Say(out, kNoServer, answer.problem);
    if (options.on_server) options.on_server(answer);
    start_options.server = answer.address;
  }
  stage(LaunchStage::Game);
  auto ids = FindProcesses(options.exe_name);
  if (ids.empty()) {
    if (options.start_game && !options.start_game()) return Say(out, kGameNotStarted, "The game did not start.");
    const auto end = Clock::now() + options.game_timeout;
    while ((ids = FindProcesses(options.exe_name)).empty()) {
      if (Clock::now() >= end) return Say(out, kGameNotStarted, "The game did not start.");
      std::this_thread::sleep_for(kPoll);
    }
  }
  if (ids.size() > 1) return Say(out, kTwoCopies, "More than one copy of the game runs. Close one and start again.");
  const std::uint32_t id = ids.front();

  const Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, id));
  if (!process) return GetLastError() == ERROR_ACCESS_DENIED ? AccessDenied(out) : GameClosed(out);
  const auto path = ProcessPath(process.get());
  if (!path) return HasEnded(process.get()) ? GameClosed(out) : AccessDenied(out);
  if (!options.is_supported(Sha256File(*path).value_or(""))) return Unsupported(out);

  const auto mods = OtherMods(path->parent_path());
  if (!mods.empty()) {
    std::string names;
    for (const auto& name : mods) names += (names.empty() ? "" : ", ") + Utf8(name);
    return Say(out, kOtherMods, "Other mods are in the game folder: " + names + ". Move them out and start again.");
  }

  switch (WaitForVisibleWindow(id, options.window_timeout)) {
    case WindowResult::ProcessEnded: return GameClosed(out);
    case WindowResult::TimedOut: return Say(out, kGameNotStarted, "The game did not open its window. Remuda did not load.");
    case WindowResult::Visible: break;
  }
  stage(LaunchStage::Module);
  // The module reads the options while it starts. They exist until this function ends.
  const StartOptionsWriter start(id, start_options);
  if (!start.Ok()) return Say(out, kNotLoaded, "Remuda could not load. Windows refused shared memory.");
  switch (LoadModule(id, options.dll)) {
    case LoadResult::AccessDenied: return AccessDenied(out);
    case LoadResult::ProcessEnded: return GameClosed(out);
    case LoadResult::Failed: return Say(out, kNotLoaded, "Remuda could not load. See the log.");
    case LoadResult::TimedOut: return NotSure(out);
    case LoadResult::Loaded:
    case LoadResult::AlreadyLoaded: break;
  }
  const ExitCode loaded = ReportModule(process.get(), id, options, out);
  const bool follow = loaded == kLoaded && options.on_stage && options.start.world;
  return follow ? FollowStart(process.get(), id, options, out) : loaded;
}

ExitCode StopModule(const LauncherOptions& options, std::ostream& out) {
  bool stopped = false;
  for (const std::uint32_t id : FindProcesses(options.exe_name)) {
    const Handle stop(OpenEventW(EVENT_MODIFY_STATE, FALSE, StopEventName(id).c_str()));
    if (!stop) continue;
    SetEvent(stop.get());
    const auto end = Clock::now() + std::chrono::seconds(5);
    ModuleReport report = ReadModuleState(id);
    while (report.status == ModuleStatus::Running) {
      if (Clock::now() >= end) return Say(out, kNotLoaded, "Remuda did not stop. Close the game.");
      std::this_thread::sleep_for(kPoll);
      report = ReadModuleState(id);
    }
    if (!report.saves_guarded) {
      return Say(out, kNotLoaded, "Remuda stopped, but it cannot protect your saves. Close the game now. Do not save.");
    }
    stopped = true;
  }
  if (!stopped) return Say(out, kNothingToStop, "Remuda does not run in the game.");
  return Say(out, kLoaded, "Remuda stopped. The game cannot save until you restart it.");
}

}  // namespace remuda
