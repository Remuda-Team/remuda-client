#pragma once

#include <windows.h>

#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// The folder that holds the test program, the client and the dummy game.
std::filesystem::path BinFolder();

// A new, empty folder that is deleted at the end of the test.
class TempFolder {
 public:
  explicit TempFolder(const std::wstring& name);
  ~TempFolder();
  const std::filesystem::path& Path() const { return path_; }

 private:
  std::filesystem::path path_;
};

// A program that is always stopped at the end of the test.
class ChildProcess {
 public:
  ChildProcess(const std::filesystem::path& program, const std::vector<std::wstring>& arguments);
  ChildProcess(const ChildProcess&) = delete;
  ~ChildProcess();
  uint32_t Pid() const { return pid_; }
  HANDLE Handle() const { return process_; }
  bool Running() const;
  bool WaitForExit(std::chrono::milliseconds timeout) const;

 private:
  HANDLE job_ = nullptr;
  HANDLE process_ = nullptr;
  uint32_t pid_ = 0;
};

// Checks every 10 ms until `condition` is true. False if `timeout` passes first.
bool Eventually(const std::function<bool()>& condition,
                std::chrono::milliseconds timeout = std::chrono::seconds(5));

std::vector<std::string> ReadLines(const std::filesystem::path& file);
int CountStarting(const std::vector<std::string>& lines, const std::string& start);
