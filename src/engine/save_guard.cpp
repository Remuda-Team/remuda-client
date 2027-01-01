#include "engine/save_guard.h"

#include <array>
#include <atomic>
#include <cstring>
#include <string>
#include <string_view>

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
void* g_original_cloud = nullptr;
std::atomic<std::uint64_t> g_saves{0};
std::atomic<std::uint64_t> g_cloud{0};

// The game keeps this save in memory only. If it is missing, the game saves it again and again.
constexpr std::string_view kMemorySave = "RDR2MPSAVE.SAV";

using WriteSaveFunction = std::uint64_t (*)(std::uint8_t* storage, std::uint64_t user, std::uint64_t device, const wchar_t* title,
                                            const char* name, const void* data, std::uint64_t size, std::uint64_t overwrite,
                                            const char* details);
WriteSaveFunction g_original_write = nullptr;

// A fault can repeat a save many times, so the log gets the first lines and then each 100th.
void ReportRefusal(const char* what, std::uint64_t count) {
  if (count <= 10 || count % 100 == 0) (*g_report)(std::string(what) + " refused n=" + std::to_string(count));
}

std::uint64_t WriteSave(std::uint8_t* storage, std::uint64_t user, std::uint64_t device, const wchar_t* title, const char* name,
                        const void* data, std::uint64_t size, std::uint64_t overwrite, const char* details) {
  if (name && name == kMemorySave) return g_original_write(storage, user, device, title, name, data, size, overwrite, details);
  ReportRefusal("save", ++g_saves);
  std::int32_t state = 0;
  std::memcpy(&state, storage + kStateOffset, sizeof state);
  if (state != kIdle) return 0;
  std::memcpy(storage + kStateOffset, &kWritten, sizeof kWritten);
  return 1;
}

std::uint64_t CloudSave() {
  ReportRefusal("cloud", ++g_cloud);
  return 0;
}
}  // namespace

bool SaveGuard::Install(void* write_save, void* cloud_save, Report report) {
  g_report = new Report(std::move(report));
  g_saves = g_cloud = 0;
  auto* hooks = new HookSet;
  const std::array requests{HookRequest{write_save, reinterpret_cast<void*>(&WriteSave), reinterpret_cast<void**>(&g_original_write)},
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
