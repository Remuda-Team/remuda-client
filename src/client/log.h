#pragma once

#include <windows.h>

#include <filesystem>
#include <string_view>

namespace remuda {

// A plain text log. Each line is written straight away, so it survives a crash.
class Log {
 public:
  // Starts a new file, creating its folder if needed.
  explicit Log(const std::filesystem::path& file);
  Log(const Log&) = delete;
  Log& operator=(const Log&) = delete;
  ~Log();

  bool IsOpen() const { return file_ != INVALID_HANDLE_VALUE; }
  // Several threads may write: each line goes to Windows in one piece.
  void Line(std::string_view text);

 private:
  HANDLE file_;
};

}  // namespace remuda
