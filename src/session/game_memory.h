#pragma once

#include <windows.h>

#include <cstdint>

namespace remuda {

// Where the game keeps the objects of a session. All of them are offsets from the start of the game.
struct SessionData {
  std::uint32_t state;        // int: 3 playing, 4 paused, 5 loading, 6 quitting
  std::uint32_t network;      // pointer to the network manager
  std::uint32_t allocator;    // pointer, not null when the network has memory
  std::uint32_t player_index; // pointer to an object. Its int +0x2938 is the index of the local player
  std::uint32_t multiplayer;  // pointer to the multiplayer manager. Its byte +0x1634 is 1 after the start
  std::uint32_t objects;      // pointer, not null after the start of multiplayer
};
inline constexpr SessionData kRealSessionData{0x22d9bd0, 0x2c45620, 0x2c455d8, 0x2c456e8, 0x2c456b8, 0x2c82688};

inline constexpr std::size_t kMultiplayerMark = 0x1634;
inline constexpr std::size_t kSessionInner = 0xca0;  // the inner session, in a session
inline constexpr std::size_t kInnerState = 0x8, kInnerMembers = 0x5e8, kInnerRequest = 0x6f0;

// Reads through Windows. An address that is not readable gives false, and no crash.
template <typename T>
bool SafeRead(const void* address, T& out) {
  SIZE_T read = 0;
  return ReadProcessMemory(GetCurrentProcess(), address, &out, sizeof out, &read) && read == sizeof out;
}
inline std::uint8_t* ReadPointer(const std::uint8_t* address) {
  std::uint8_t* pointer = nullptr;
  return SafeRead(address, pointer) ? pointer : nullptr;
}

}  // namespace remuda
