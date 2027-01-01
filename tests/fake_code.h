#pragma once

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <stdexcept>

// Small functions in memory that stand in for functions of the game.
// Each one adds 1 to its counter and returns 1.
class FakeCode {
 public:
  static constexpr std::size_t kStep = 0x40;

  explicit FakeCode(int functions) {
    memory_ = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 0x2000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!memory_) throw std::runtime_error("no memory");
    for (int i = 0; i < functions; ++i) Write(i);
  }
  // The memory stays: the hook library keeps addresses in it until the test program ends.
  ~FakeCode() = default;
  FakeCode(const FakeCode&) = delete;
  FakeCode& operator=(const FakeCode&) = delete;

  std::uint8_t* Base() const { return memory_; }
  static constexpr std::size_t Size() { return 0x1000; }
  static constexpr std::uint32_t Rva(int i) { return static_cast<std::uint32_t>(i * kStep); }
  void* At(int i) const { return memory_ + Rva(i); }
  int Call(int i) const { return reinterpret_cast<int (*)()>(At(i))(); }
  int& Calls(int i) const { return reinterpret_cast<int*>(memory_ + 0x1000)[i]; }

  // Replaces the start of a function with "return value", as another mod or a protection can do.
  void WriteReturn(int i, int value) {
    auto* p = static_cast<std::uint8_t*>(At(i));
    p[0] = 0xB8;  // mov eax, value
    std::memcpy(p + 1, &value, 4);
    p[5] = 0xC3;  // ret
    FlushInstructionCache(GetCurrentProcess(), p, 6);
  }

 private:
  void Write(int i) {
    auto* p = static_cast<std::uint8_t*>(At(i));
    const std::uint8_t body[] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0,  // mov rax, address of the counter
                                 0xFF, 0x00,                          // inc dword [rax]
                                 0xB8, 1, 0, 0, 0,                    // mov eax, 1
                                 0xC3};                               // ret
    std::memcpy(p, body, sizeof body);
    const auto counter = reinterpret_cast<std::uint64_t>(&Calls(i));
    std::memcpy(p + 2, &counter, 8);
    FlushInstructionCache(GetCurrentProcess(), p, sizeof body);
  }
  std::uint8_t* memory_ = nullptr;
};
