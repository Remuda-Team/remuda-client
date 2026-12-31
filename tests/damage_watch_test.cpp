#include "client/damage_watch.h"

#include <doctest/doctest.h>
#include <windows.h>

#include <algorithm>
#include <format>

using namespace remuda;

namespace {

// Nothing is there. Only the address matters.
const std::span<const uint8_t> kImage(reinterpret_cast<const uint8_t*>(0x123456780000), 0x1000);
constexpr uint64_t kDamaged = 0x123400000000;

struct Memory {
  explicit Memory(DWORD protection = PAGE_READWRITE)
      : values(static_cast<uint64_t*>(
            VirtualAlloc(nullptr, 0x300000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE))) {
    REQUIRE(values);
    values[kPlace] = kDamaged;
    DWORD old = 0;
    REQUIRE(VirtualProtect(values, 0x300000, protection, &old));
  }
  ~Memory() { VirtualFree(values, 0, MEM_RELEASE); }
  uint64_t Address(size_t index) const { return reinterpret_cast<uint64_t>(values + index); }

  static constexpr size_t kPlace = 0x40000;  // well past the first megabyte
  uint64_t* values;
};

bool Finds(uint64_t address) {
  const auto found = FindDamage(kImage);
  return std::count(found.begin(), found.end(), address) == 1;
}

}  // namespace

TEST_CASE("damaged addresses are found in the game's data") {
  Memory memory;
  CHECK(Finds(memory.Address(Memory::kPlace)));
  memory.values[Memory::kPlace] = kDamaged + 8;
  CHECK_FALSE(Finds(memory.Address(Memory::kPlace)));
  // Places that nothing may touch are left alone.
  Memory guarded(PAGE_READWRITE | PAGE_GUARD);
  CHECK_FALSE(Finds(guarded.Address(Memory::kPlace)));
  MEMORY_BASIC_INFORMATION info{};
  VirtualQuery(guarded.values, &info, sizeof(info));
  CHECK((info.Protect & PAGE_GUARD) != 0);
}

TEST_CASE("each damaged place is reported once, with what is around it") {
  std::vector<std::string> lines;
  DamageWatch watch(kImage, [&](const std::string& line) { lines.push_back(line); });
  Memory memory;
  const auto count = [&](size_t index) {
    const auto start = std::format("memory damage from={:#x} ", memory.Address(index) - 64);
    return std::count_if(lines.begin(), lines.end(),
                         [&](const std::string& line) { return line.starts_with(start); });
  };
  watch.Check(5);
  REQUIRE(!lines.empty());
  CHECK(lines[0].starts_with("damage t=5 new="));
  CHECK(count(Memory::kPlace) == 1);
  const size_t before = lines.size();
  watch.Check(6);
  CHECK(lines.size() == before);
  memory.values[100] = kDamaged;
  watch.Check(7);
  CHECK(lines[before] == "damage t=7 new=1");
  CHECK(count(100) == 1);
  // A lot of damage does not fill the disk.
  std::fill(memory.values + 1000, memory.values + 9000, kDamaged);
  watch.Check(8);
  CHECK(lines.size() < 200);
}
