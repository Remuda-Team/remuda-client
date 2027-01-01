#pragma once

#include <windows.h>

#include <atomic>
#include <filesystem>
#include <string>

// An empty directory that is deleted at the end of the test.
struct TempDir {
  std::filesystem::path path;

  TempDir() {
    static std::atomic<int> count{0};
    path = std::filesystem::temp_directory_path() /
           (L"remuda-test-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(count++));
    std::filesystem::create_directories(path);
  }
  ~TempDir() {
    std::error_code ignored;
    std::filesystem::remove_all(path, ignored);
  }
  TempDir(const TempDir&) = delete;
  TempDir& operator=(const TempDir&) = delete;
};
