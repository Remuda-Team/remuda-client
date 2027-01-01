#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>

// Small functions in memory that stand in for functions of the game.
// Each one adds 1 to its counter, keeps its first nine arguments, and returns the value in its record (1 at the start).
class FakeCode {
 public:
  static constexpr std::size_t kStep = 0x80;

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
  struct Record {
    int calls;
    std::uint64_t arguments[4];
    std::uint64_t result;
    std::uint64_t stack_arguments[5];
  };
  Record& RecordOf(int i) const { return reinterpret_cast<Record*>(memory_ + 0x1000)[i]; }
  int& Calls(int i) const { return RecordOf(i).calls; }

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
    const std::uint8_t body[] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0,  // mov rax, address of the record
                                 0xFF, 0x00,                          // inc dword [rax]
                                 0x48, 0x89, 0x48, 0x08,              // mov [rax+8], rcx
                                 0x48, 0x89, 0x50, 0x10,              // mov [rax+16], rdx
                                 0x4C, 0x89, 0x40, 0x18,              // mov [rax+24], r8
                                 0x4C, 0x89, 0x48, 0x20,              // mov [rax+32], r9
                                 0x48, 0x8B, 0x4C, 0x24, 0x28, 0x48, 0x89, 0x48, 0x30,  // argument 5, through rcx
                                 0x48, 0x8B, 0x4C, 0x24, 0x30, 0x48, 0x89, 0x48, 0x38,  // argument 6
                                 0x48, 0x8B, 0x4C, 0x24, 0x38, 0x48, 0x89, 0x48, 0x40,  // argument 7
                                 0x48, 0x8B, 0x4C, 0x24, 0x40, 0x48, 0x89, 0x48, 0x48,  // argument 8
                                 0x48, 0x8B, 0x4C, 0x24, 0x48, 0x48, 0x89, 0x48, 0x50,  // argument 9
                                 0x48, 0x8B, 0x40, 0x28,              // mov rax, [rax+40]
                                 0xC3};                               // ret
    static_assert(offsetof(Record, arguments) == 8 && offsetof(Record, result) == 40);
    std::memcpy(p, body, sizeof body);
    RecordOf(i).result = 1;
    const auto record = reinterpret_cast<std::uint64_t>(&RecordOf(i));
    std::memcpy(p + 2, &record, 8);
    FlushInstructionCache(GetCurrentProcess(), p, sizeof body);
  }
  std::uint8_t* memory_ = nullptr;
};
