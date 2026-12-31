#include "lossy_link.h"

LossyLink::LossyLink(uint32_t seed, double loss, uint32_t delayMs, uint32_t jitterMs)
    : random_(seed), loss_(loss), delayMs_(delayMs), jitterMs_(jitterMs) {}

void LossyLink::Send(std::vector<uint8_t> bytes, uint64_t nowMs) {
  if (std::uniform_real_distribution<>(0, 1)(random_) < loss_) return;
  const uint64_t earliest = nowMs + delayMs_ - jitterMs_;
  const uint64_t extra = std::uniform_int_distribution<uint32_t>(0, 2 * jitterMs_)(random_);
  inFlight_.emplace(earliest + extra, std::move(bytes));
}

std::vector<std::vector<uint8_t>> LossyLink::Receive(uint64_t nowMs) {
  std::vector<std::vector<uint8_t>> arrived;
  const auto end = inFlight_.upper_bound(nowMs);
  for (auto it = inFlight_.begin(); it != end; ++it) arrived.push_back(std::move(it->second));
  inFlight_.erase(inFlight_.begin(), end);
  return arrived;
}
