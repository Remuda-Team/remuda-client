#include "engine/save_guard.h"

#include <array>
#include <atomic>
#include <cstring>
#include <string>

#include "engine/hook_set.h"

namespace remuda {
namespace {
// The storage object of the game: +0x54 is its state.
constexpr std::size_t kStateOffset = 0x54;
constexpr std::int32_t kIdle = 0;
constexpr std::int32_t kWritten = 7;

// Never deleted, because the guard must stay until the process ends.
HookSet* g_hooks = nullptr;
SaveGuard::Report* g_report = nullptr;
void* g_original_write = nullptr;
void* g_original_cloud = nullptr;
std::atomic<std::uint64_t> g_saves{0};
std::atomic<std::uint64_t> g_cloud{0};

bool WriteSave(std::uint8_t* storage) {
  std::int32_t state = 0;
  std::memcpy(&state, storage + kStateOffset, sizeof state);
  (*g_report)("save refused n=" + std::to_string(++g_saves));
  if (state != kIdle) return false;
  std::memcpy(storage + kStateOffset, &kWritten, sizeof kWritten);
  return true;
}

std::uint64_t CloudSave() {
  (*g_report)("cloud refused n=" + std::to_string(++g_cloud));
  return 0;
}
}  // namespace

bool SaveGuard::Install(void* write_save, void* cloud_save, Report report) {
  g_report = new Report(std::move(report));
  auto* hooks = new HookSet;
  const std::array requests{HookRequest{write_save, reinterpret_cast<void*>(&WriteSave), &g_original_write},
                            HookRequest{cloud_save, reinterpret_cast<void*>(&CloudSave), &g_original_cloud}};
  if (!hooks->Install(requests)) {
    delete hooks;
    return false;
  }
  g_hooks = hooks;
  return true;
}

bool SaveGuard::Installed() { return g_hooks != nullptr; }

bool SaveGuard::Intact() { return g_hooks && g_hooks->Intact(); }

std::uint64_t SaveGuard::Refused() { return g_saves; }

}  // namespace remuda
