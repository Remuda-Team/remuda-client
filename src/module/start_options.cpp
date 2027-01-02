#include "module/start_options.h"

#include <windows.h>

#include <format>

namespace remuda {
namespace {
// The version changes with the layout, so that a launcher and a module of different versions do not mix.
struct Layout {
  std::uint32_t version;
  std::uint32_t world, session, test_kill;
};
constexpr std::uint32_t kVersion = 1;
std::wstring OptionsName(std::uint32_t process_id) { return std::format(L"Local\\RemudaStart-{}", process_id); }
}  // namespace

StartOptionsWriter::StartOptionsWriter(std::uint32_t process_id, const StartOptions& options) {
  const HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Layout), OptionsName(process_id).c_str());
  auto* layout = mapping ? static_cast<Layout*>(MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(Layout))) : nullptr;
  if (!layout) {
    if (mapping) CloseHandle(mapping);
    return;
  }
  *layout = {kVersion, options.world, options.session, options.test_kill};
  UnmapViewOfFile(layout);
  mapping_ = mapping;
}
StartOptionsWriter::~StartOptionsWriter() {
  if (mapping_) CloseHandle(mapping_);
}

StartOptions ReadStartOptions(std::uint32_t process_id) {
  const HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, OptionsName(process_id).c_str());
  if (!mapping) return {};
  StartOptions options;
  if (const auto* layout = static_cast<const Layout*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(Layout)))) {
    if (layout->version == kVersion) options = {layout->world != 0, layout->session != 0, layout->test_kill != 0};
    UnmapViewOfFile(layout);
  }
  CloseHandle(mapping);
  return options;
}

}  // namespace remuda
