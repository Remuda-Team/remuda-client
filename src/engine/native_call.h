#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <initializer_list>

namespace remuda {

// The call context that each script function of the game gets in rcx.
struct NativeContext {
  std::uint64_t* result;
  std::int32_t count;
  std::int32_t unused_1;
  const std::uint64_t* arguments;
  std::int32_t vector_count;  // the function adds the vectors that it wants to write back
  std::int32_t unused_2;
  float* vector_targets[4];
  alignas(16) float vectors[4][4];
};
static_assert(offsetof(NativeContext, arguments) == 0x10 && offsetof(NativeContext, vector_count) == 0x18);
static_assert(offsetof(NativeContext, vector_targets) == 0x20 && offsetof(NativeContext, vectors) == 0x40);

using Native = void (*)(NativeContext*);

inline std::uint64_t Argument(std::int32_t value) { return static_cast<std::uint32_t>(value); }
inline std::uint64_t Argument(std::uint32_t value) { return value; }
inline std::uint64_t Argument(float value) { return std::bit_cast<std::uint32_t>(value); }
inline std::uint64_t Argument(const void* value) { return reinterpret_cast<std::uint64_t>(value); }

// Calls a script function of the game. Call it on the thread of the game only.
template <typename... T>
std::uint64_t CallNative(void* function, T... values) {
  const std::array<std::uint64_t, sizeof...(T) + 1> arguments{Argument(values)...};
  std::uint64_t result[4]{};
  NativeContext context{};
  context.result = result;
  context.count = static_cast<std::int32_t>(sizeof...(T));
  context.arguments = arguments.data();
  reinterpret_cast<Native>(function)(&context);
  return result[0];
}

}  // namespace remuda
