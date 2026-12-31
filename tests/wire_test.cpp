#include "net/wire.h"

#include <doctest/doctest.h>

#include <random>

using namespace remuda;

namespace {
using Bytes = std::vector<uint8_t>;

const Message kExample{Kind::GamePacket, 0x0102, 0x0304, 0x1122334455667788, {0xAA}};
const Bytes kExampleBytes = {0x52, 0x4D, 0x01, 0x05, 0x02, 0x01, 0x04, 0x03, 0x88, 0x77,
                             0x66, 0x55, 0x44, 0x33, 0x22, 0x11, 0x01, 0x00, 0xAA};

Bytes With(size_t index, uint8_t value) {
  Bytes bytes = kExampleBytes;
  bytes[index] = value;
  return bytes;
}
}  // namespace

TEST_CASE("the layout is exactly this, byte for byte") {
  CHECK(Encode(kExample) == kExampleBytes);
  CHECK(Decode(kExampleBytes) == kExample);
}

TEST_CASE("a round trip keeps every field") {
  for (size_t size : {size_t{0}, size_t{1}, size_t{1024}}) {
    CAPTURE(size);
    const Message message{Kind::Bye, 65535, 1, 0xFFFFFFFFFFFFFFFF, Bytes(size, 0x5A)};
    CHECK(Decode(Encode(message)) == message);
  }
}

TEST_CASE("bad datagrams are rejected") {
  CHECK_FALSE(Decode({}).has_value());
  for (size_t size = 0; size < kExampleBytes.size(); ++size) {
    CAPTURE(size);
    CHECK_FALSE(Decode(std::span(kExampleBytes).first(size)).has_value());
  }
  CHECK_FALSE(Decode(With(0, 0x53)).has_value());   // magic
  CHECK_FALSE(Decode(With(1, 0x4E)).has_value());   // magic
  CHECK_FALSE(Decode(With(2, 2)).has_value());      // version
  CHECK_FALSE(Decode(With(3, 0)).has_value());      // kind
  CHECK_FALSE(Decode(With(3, 8)).has_value());      // kind
  CHECK_FALSE(Decode(With(16, 2)).has_value());     // says more than there is
  CHECK_FALSE(Decode(With(16, 0)).has_value());     // says less than there is
  CHECK_FALSE(Decode(With(17, 1)).has_value());     // says 257

  Bytes tooLong(kHeaderSize + 1025);
  std::copy_n(kExampleBytes.begin(), kHeaderSize, tooLong.begin());
  tooLong[16] = 0x01;
  tooLong[17] = 0x04;
  CHECK_FALSE(Decode(tooLong).has_value());
}

TEST_CASE("random bytes are never read past the end") {
  std::mt19937 random(1);
  int accepted = 0;
  for (int i = 0; i < 100'000; ++i) {
    // Its own allocation, so that a debug build notices any read past the end.
    Bytes bytes(random() % 1200);
    for (auto& byte : bytes) byte = static_cast<uint8_t>(random());
    // Half of them start like a real one, so that the later checks are reached too.
    if (i % 2 && bytes.size() >= 4) std::copy_n(kExampleBytes.begin(), 4, bytes.begin());
    if (i % 4 == 3 && bytes.size() >= kHeaderSize) {
      const size_t size = bytes.size() - kHeaderSize;
      bytes[16] = static_cast<uint8_t>(size);
      bytes[17] = static_cast<uint8_t>(size >> 8);
    }
    if (const auto message = Decode(bytes)) {
      ++accepted;
      if (Encode(*message) != bytes) FAIL("accepted bytes that do not encode back");
    }
  }
  CHECK(accepted > 10'000);
}
