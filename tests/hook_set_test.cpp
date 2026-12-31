#include "client/hook_set.h"

#include <doctest/doctest.h>

#include <windows.h>

#include <cstring>

using namespace remuda;

namespace {

__declspec(noinline) int Add(int a, int b) { return a + b; }
__declspec(noinline) int Multiply(int a, int b) { return a * b; }

// Called through volatile pointers so the compiler cannot work the results out in advance.
int (*volatile callAdd)(int, int) = Add;
int (*volatile callMultiply)(int, int) = Multiply;

int (*originalAdd)(int, int) = nullptr;
int (*originalMultiply)(int, int) = nullptr;
int AddPlusOne(int a, int b) { return originalAdd(a, b) + 1; }
int MultiplyPlusOne(int a, int b) { return originalMultiply(a, b) + 1; }

HookRequest AddRequest() {
  return {reinterpret_cast<void*>(callAdd), reinterpret_cast<void*>(AddPlusOne),
          reinterpret_cast<void**>(&originalAdd)};
}
HookRequest MultiplyRequest() {
  return {reinterpret_cast<void*>(callMultiply), reinterpret_cast<void*>(MultiplyPlusOne),
          reinterpret_cast<void**>(&originalMultiply)};
}

// Only the five patched bytes: in debug builds the next function can start right after them.
using Bytes = std::array<uint8_t, 5>;
Bytes Read(int (*function)(int, int)) {
  Bytes bytes;
  std::memcpy(bytes.data(), reinterpret_cast<void*>(function), bytes.size());
  return bytes;
}
// Plays the part of a protection that rewrites the game's code.
void Write(int (*function)(int, int), const Bytes& bytes) {
  void* address = reinterpret_cast<void*>(function);
  DWORD old = 0;
  REQUIRE(VirtualProtect(address, bytes.size(), PAGE_EXECUTE_READWRITE, &old));
  std::memcpy(address, bytes.data(), bytes.size());
  VirtualProtect(address, bytes.size(), old, &old);
  FlushInstructionCache(GetCurrentProcess(), address, bytes.size());
}

}  // namespace

TEST_CASE("the detour runs and can still call the original") {
  HookSet set;
  const HookRequest requests[] = {AddRequest(), MultiplyRequest()};
  REQUIRE(set.Install(requests));
  CHECK(callAdd(2, 3) == 6);
  CHECK(callMultiply(2, 3) == 7);
  CHECK(set.Intact());

  set.Remove();
  CHECK(callAdd(2, 3) == 5);
  CHECK(callMultiply(2, 3) == 6);
}

TEST_CASE("one bad target leaves nothing hooked") {
  HookSet set;
  void* unused = nullptr;
  const HookRequest requests[] = {AddRequest(),
                                  {nullptr, reinterpret_cast<void*>(AddPlusOne), &unused}};
  CHECK_FALSE(set.Install(requests));
  CHECK(callAdd(2, 3) == 5);
}

TEST_CASE("one target that cannot be written leaves nothing hooked") {
  // Memory that can be run, but that Windows refuses to make writable.
  HANDLE section = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_EXECUTE_READWRITE, 0,
                                      4096, nullptr);
  void* writable = MapViewOfFile(section, FILE_MAP_WRITE, 0, 0, 0);
  void* locked = MapViewOfFile(section, FILE_MAP_READ | FILE_MAP_EXECUTE, 0, 0, 0);
  REQUIRE(writable);
  REQUIRE(locked);
  std::memset(writable, 0x90, 64);  // does nothing, sixty-four times

  HookSet set;
  void* unused = nullptr;
  const HookRequest requests[] = {AddRequest(),
                                  {locked, reinterpret_cast<void*>(AddPlusOne), &unused}};
  CHECK_FALSE(set.Install(requests));
  CHECK(callAdd(2, 3) == 5);
  // A thread may have entered the detour in between, so the way back must still exist.
  CHECK(originalAdd(2, 3) == 5);

  UnmapViewOfFile(locked);
  UnmapViewOfFile(writable);
  CloseHandle(section);
}

TEST_CASE("the same target twice is refused") {
  HookSet set;
  const HookRequest requests[] = {AddRequest(), AddRequest()};
  CHECK_FALSE(set.Install(requests));
  CHECK(callAdd(2, 3) == 5);
}

TEST_CASE("hooks go away with the set") {
  {
    HookSet set;
    const HookRequest requests[] = {AddRequest()};
    REQUIRE(set.Install(requests));
  }
  CHECK(callAdd(2, 3) == 5);
}

TEST_CASE("removing twice is safe, and the set can be used again") {
  HookSet set;
  const HookRequest requests[] = {AddRequest()};
  REQUIRE(set.Install(requests));
  set.Remove();
  set.Remove();
  CHECK(callAdd(2, 3) == 5);
  REQUIRE(set.Install(requests));
  CHECK(callAdd(2, 3) == 6);
}

TEST_CASE("an overwritten hook is noticed and then left alone") {
  const Bytes clean = Read(callAdd);
  HookSet set;
  const HookRequest requests[] = {AddRequest(), MultiplyRequest()};
  REQUIRE(set.Install(requests));

  Bytes foreign = Read(callAdd);
  foreign[4] ^= 0x01;
  Write(callAdd, foreign);
  CHECK_FALSE(set.Intact());

  set.Remove();
  CHECK(Read(callAdd) == foreign);
  CHECK(callMultiply(2, 3) == 6);
  Write(callAdd, clean);
  CHECK(callAdd(2, 3) == 5);
}
