#include "client/log.h"

#include <string>

namespace remuda {

Log::Log(const std::filesystem::path& file) {
  std::error_code ignored;
  std::filesystem::create_directories(file.parent_path(), ignored);
  file_ = CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                      CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}

Log::~Log() {
  if (IsOpen()) CloseHandle(file_);
}

void Log::Line(std::string_view text) {
  if (IsOpen()) WriteLine(file_, text);
}

void WriteLine(HANDLE file, std::string_view text) {
  DWORD written = 0;
  char shortLine[512];
  if (text.size() < sizeof(shortLine)) {
    text.copy(shortLine, text.size());
    shortLine[text.size()] = '\n';
    WriteFile(file, shortLine, static_cast<DWORD>(text.size() + 1), &written, nullptr);
    return;
  }
  std::string line(text);
  line += '\n';
  WriteFile(file, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
}

}  // namespace remuda
