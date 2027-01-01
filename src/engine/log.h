#pragma once

#include <filesystem>
#include <fstream>
#include <mutex>
#include <string_view>

namespace remuda {

// A text log. Each line goes to the disk at once. Any thread can write.
class Log {
 public:
  // Makes the folder, and replaces an older file with the same name.
  explicit Log(const std::filesystem::path& path);
  bool IsOpen() const { return file_.is_open(); }
  void Line(std::string_view text);

 private:
  std::mutex mutex_;
  std::ofstream file_;
};

}  // namespace remuda
