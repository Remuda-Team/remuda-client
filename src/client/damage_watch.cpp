#include "client/damage_watch.h"

#include <windows.h>

#include <algorithm>
#include <format>

#include "client/fault_log.h"

namespace remuda {
namespace {

constexpr size_t kChunk = 1 << 20;
constexpr size_t kMaxReported = 60;

// The game's ordinary data. Reading a guard page would change it, and graphics memory is slow.
bool IsData(const MEMORY_BASIC_INFORMATION& region) {
  return region.State == MEM_COMMIT && region.Type == MEM_PRIVATE &&
         region.Protect == PAGE_READWRITE;
}

}  // namespace

std::vector<uint64_t> FindDamage(std::span<const uint8_t> image) {
  const uint64_t damaged = reinterpret_cast<uint64_t>(image.data()) & 0xffffffff00000000;
  std::vector<uint64_t> found;
  if (damaged == 0) return found;
  std::vector<uint64_t> chunk(kChunk / sizeof(uint64_t));
  const auto ours = reinterpret_cast<uint64_t>(chunk.data());
  ULONG_PTR stackLow = 0;
  ULONG_PTR stackHigh = 0;
  GetCurrentThreadStackLimits(&stackLow, &stackHigh);

  MEMORY_BASIC_INFORMATION region{};
  for (const uint8_t* at = nullptr; VirtualQuery(at, &region, sizeof(region)) != 0;
       at = static_cast<const uint8_t*>(region.BaseAddress) + region.RegionSize) {
    const auto start = reinterpret_cast<uint64_t>(region.BaseAddress);
    if (!IsData(region) || (start >= stackLow && start < stackHigh)) continue;
    for (uint64_t from = start; from < start + region.RegionSize; from += kChunk) {
      const size_t size = std::min<uint64_t>(kChunk, start + region.RegionSize - from);
      SIZE_T read = 0;
      // Through Windows: the game may free this memory at any moment.
      if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(from),
                             chunk.data(), size, &read)) {
        continue;
      }
      for (size_t i = 0; i < read / sizeof(uint64_t); ++i) {
        const uint64_t place = from + i * sizeof(uint64_t);
        // Our own copy of what we read does not count.
        if (chunk[i] == damaged && (place < ours || place >= ours + kChunk)) {
          found.push_back(place);
        }
      }
    }
  }
  return found;
}

void DamageWatch::Check(long long seconds) {
  std::vector<uint64_t> fresh;
  for (const uint64_t place : FindDamage(image_)) {
    if (known_.insert(place).second) fresh.push_back(place);
  }
  if (fresh.empty()) return;
  log_(std::format("damage t={} new={}", seconds, fresh.size()));
  for (const uint64_t place : fresh) {
    if (reported_ >= kMaxReported) return;
    ++reported_;
    const FaultText memory = FormatMemory("damage", place, image_);
    if (memory.size != 0) log_(std::string(memory.Text()));
  }
}

}  // namespace remuda
