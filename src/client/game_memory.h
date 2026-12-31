#pragma once

#include <windows.h>

#include <cstdint>
#include <span>

namespace remuda {

// Where the game keeps the objects a session needs. Offsets are from the start of the program.
constexpr uint32_t kManagerPointer = 0x2c45620;
constexpr uint32_t kAllocatorPointer = 0x2c455d8;
constexpr uint32_t kIndexHolderPointer = 0x2c456e8;
constexpr uint32_t kHolderPlayerIndex = 0x2938;
constexpr uint32_t kMultiplayerPointer = 0x2c456b8;
constexpr uint32_t kMultiplayerObjects = 0x2c82688;
// What the game is doing: 3 playing, 4 paused, 5 loading, 6 quitting.
constexpr uint32_t kGameState = 0x22d9bd0;
constexpr int kGameLoading = 5;
// The part of the program that is scrambled on disk. Remuda keeps out of it.
constexpr uint32_t kScrambledBegin = 0x1000;
constexpr uint32_t kScrambledEnd = 0xfb000;
// In the object that runs the game's own multiplayer system. A byte.
constexpr uint32_t kMultiplayerStarted = 0x1634;
// In the manager.
constexpr uint32_t kManagerNetState = 0x4c;
constexpr uint32_t kManagerPlayers = 0xcf0;
constexpr uint32_t kManagerSessions = 0xcf8;
// In a session.
constexpr uint32_t kSessionInner = 0xca0;
constexpr uint32_t kInnerState = 0x8;
constexpr uint32_t kInnerMembers = 0x5e8;

// Reads through Windows, so an address that is not readable is an error and not a crash.
template <typename T>
bool SafeRead(uint64_t address, T& out) {
  SIZE_T read = 0;
  return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address), &out,
                           sizeof(T), &read) &&
         read == sizeof(T);
}

inline bool ReadImagePointer(std::span<const uint8_t> image, uint32_t rva, uint64_t& out) {
  if (image.size() < rva + sizeof(out)) return false;
  return SafeRead(reinterpret_cast<uint64_t>(image.data()) + rva, out);
}

}  // namespace remuda
