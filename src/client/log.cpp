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
  if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
}

void Log::Line(std::string_view text) {
  if (file_ == INVALID_HANDLE_VALUE) return;
  std::string line(text);
  line += '\n';
  DWORD written = 0;
  WriteFile(file_, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
}

}  // namespace remuda
