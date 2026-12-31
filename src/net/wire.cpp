#include "net/wire.h"

#include <algorithm>
#include <cassert>

namespace remuda {
namespace {

constexpr uint8_t kStart[] = {'R', 'M', 1};

template <typename T>
void Put(std::vector<uint8_t>& out, T value) {
  for (size_t i = 0; i < sizeof(T); ++i) out.push_back(static_cast<uint8_t>(value >> (8 * i)));
}

template <typename T>
T Get(std::span<const uint8_t> bytes, size_t offset) {
  T value = 0;
  for (size_t i = 0; i < sizeof(T); ++i) value |= static_cast<T>(T{bytes[offset + i]} << (8 * i));
  return value;
}

}  // namespace

std::vector<uint8_t> Encode(const Message& message) {
  assert(message.payload.size() <= kMaxPayload);
  std::vector<uint8_t> out;
  out.reserve(kHeaderSize + message.payload.size());
  out.insert(out.end(), std::begin(kStart), std::end(kStart));
  out.push_back(static_cast<uint8_t>(message.kind));
  Put(out, message.sender);
  Put(out, message.target);
  Put(out, message.token);
  Put(out, static_cast<uint16_t>(message.payload.size()));
  out.insert(out.end(), message.payload.begin(), message.payload.end());
  return out;
}

std::optional<Message> Decode(std::span<const uint8_t> bytes) {
  if (bytes.size() < kHeaderSize || bytes.size() > kHeaderSize + kMaxPayload) return std::nullopt;
  if (!std::equal(std::begin(kStart), std::end(kStart), bytes.begin())) return std::nullopt;
  if (bytes[3] < static_cast<uint8_t>(Kind::Hello) || bytes[3] > static_cast<uint8_t>(Kind::Bye)) {
    return std::nullopt;
  }
  if (Get<uint16_t>(bytes, 16) != bytes.size() - kHeaderSize) return std::nullopt;

  Message message;
  message.kind = static_cast<Kind>(bytes[3]);
  message.sender = Get<uint16_t>(bytes, 4);
  message.target = Get<uint16_t>(bytes, 6);
  message.token = Get<uint64_t>(bytes, 8);
  message.payload.assign(bytes.begin() + kHeaderSize, bytes.end());
  return message;
}

}  // namespace remuda
