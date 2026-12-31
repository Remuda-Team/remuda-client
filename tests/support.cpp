#include "support.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <fstream>
#include <thread>

std::filesystem::path BinFolder() {
  wchar_t path[MAX_PATH * 4];
  GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
  return std::filesystem::path(path).parent_path();
}

TempFolder::TempFolder(const std::wstring& name)
    : path_(std::filesystem::temp_directory_path() /
            (L"remuda-" + std::to_wstring(GetCurrentProcessId()) + L"-" + name)) {
  std::filesystem::remove_all(path_);
  std::filesystem::create_directories(path_);
}

TempFolder::~TempFolder() {
  // A program that just ended can hold its file for a moment longer.
  Eventually([&] {
    std::error_code error;
    std::filesystem::remove_all(path_, error);
    return !error;
  });
}

ChildProcess::ChildProcess(const std::filesystem::path& program,
                           const std::vector<std::wstring>& arguments) {
  std::wstring line = L"\"" + program.wstring() + L"\"";
  for (const auto& argument : arguments) line += L" \"" + argument + L"\"";

  job_ = CreateJobObjectW(nullptr, nullptr);
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
  limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits, sizeof(limits));

  STARTUPINFOW startup{sizeof(startup)};
  PROCESS_INFORMATION info{};
  REQUIRE(CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED,
                         nullptr, nullptr, &startup, &info));
  AssignProcessToJobObject(job_, info.hProcess);
  ResumeThread(info.hThread);
  CloseHandle(info.hThread);
  process_ = info.hProcess;
  pid_ = info.dwProcessId;
}

ChildProcess::~ChildProcess() {
  CloseHandle(job_);
  WaitForSingleObject(process_, 5000);
  CloseHandle(process_);
}

bool ChildProcess::Running() const { return !WaitForExit(std::chrono::milliseconds(0)); }

bool ChildProcess::WaitForExit(std::chrono::milliseconds timeout) const {
  return WaitForSingleObject(process_, static_cast<DWORD>(timeout.count())) == WAIT_OBJECT_0;
}

bool Eventually(const std::function<bool()>& condition, std::chrono::milliseconds timeout) {
  const auto end = std::chrono::steady_clock::now() + timeout;
  while (!condition()) {
    if (std::chrono::steady_clock::now() >= end) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return true;
}

std::vector<std::string> ReadLines(const std::filesystem::path& file) {
  std::ifstream stream(file);
  std::vector<std::string> lines;
  for (std::string line; std::getline(stream, line);) lines.push_back(line);
  return lines;
}

int CountStarting(const std::vector<std::string>& lines, const std::string& start) {
  return static_cast<int>(
      std::count_if(lines.begin(), lines.end(), [&](const auto& l) { return l.starts_with(start); }));
}
