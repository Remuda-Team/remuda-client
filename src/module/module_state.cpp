#include "module/module_state.h"

#include <windows.h>

#include <format>

namespace remuda {
namespace {
std::wstring StateName(std::uint32_t process_id) { return std::format(L"Local\\RemudaState-{}", process_id); }
}  // namespace

ModuleState* CreateModuleState(std::uint32_t process_id) {
  HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(ModuleState), StateName(process_id).c_str());
  if (!mapping) return nullptr;
  return static_cast<ModuleState*>(MapViewOfFile(mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(ModuleState)));
}

ModuleReport ReadModuleState(std::uint32_t process_id) {
  HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, StateName(process_id).c_str());
  if (!mapping) return {};
  ModuleReport report;
  if (const auto* state = static_cast<const ModuleState*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(ModuleState)))) {
    report = {true, state->status.load(), state->saves_guarded.load() == 1, state->stage.load(), state->problem.load()};
    UnmapViewOfFile(state);
  }
  CloseHandle(mapping);
  return report;
}

}  // namespace remuda
