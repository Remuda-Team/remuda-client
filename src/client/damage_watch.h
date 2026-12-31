#pragma once

#include <cstdint>
#include <functional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace remuda {

// For finding out who damages the game's memory. The damage we look for is an address in the game
// whose lower half was overwritten with zeros. No correct address looks like that.
//
// Returns the places in the game's data that hold one. It only reads, and never the program itself.
std::vector<uint64_t> FindDamage(std::span<const uint8_t> image);

// Reports each damaged place once. Not for normal use: the log then has pieces of memory in it.
class DamageWatch {
 public:
  using LogFn = std::function<void(const std::string&)>;

  DamageWatch(std::span<const uint8_t> image, LogFn log) : image_(image), log_(std::move(log)) {}
  void Check(long long seconds);

 private:
  std::span<const uint8_t> image_;
  LogFn log_;
  std::set<uint64_t> known_;
  size_t reported_ = 0;
};

}  // namespace remuda
