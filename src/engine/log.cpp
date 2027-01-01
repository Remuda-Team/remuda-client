#include "engine/log.h"

namespace remuda {

Log::Log(const std::filesystem::path& path) {
  std::error_code ignored;
  std::filesystem::create_directories(path.parent_path(), ignored);
  file_.open(path, std::ios::binary | std::ios::trunc);
}

void Log::Line(std::string_view text) {
  const std::scoped_lock lock(mutex_);
  file_ << text << "\r\n" << std::flush;
}

}  // namespace remuda
