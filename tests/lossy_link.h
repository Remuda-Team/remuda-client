#pragma once

#include <cstdint>
#include <map>
#include <random>
#include <vector>

// One direction of a bad connection, in simulated time. The same seed always does the same thing.
class LossyLink {
 public:
  LossyLink(uint32_t seed, double loss, uint32_t delayMs, uint32_t jitterMs);

  void Send(std::vector<uint8_t> bytes, uint64_t nowMs);
  // Everything that has arrived by now, in order of arrival.
  std::vector<std::vector<uint8_t>> Receive(uint64_t nowMs);

 private:
  std::mt19937 random_;
  double loss_;
  uint32_t delayMs_;
  uint32_t jitterMs_;
  std::multimap<uint64_t, std::vector<uint8_t>> inFlight_;
};
