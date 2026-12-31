#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace remuda {

// A function in the game that Remuda hooks or calls, and the bytes it must start with.
struct HookSite {
  const char* name;
  uint32_t rva;
  std::array<uint8_t, 16> expected;
};

// Where each site is in the list, here and in the tests.
enum SiteIndex : size_t { kPreUpdate, kSendPacket, kUnpack, kReceive, kDoCmd, kSessionHost, kHostSession, kStartMultiplayer, kSiteCount };

// The sites for the supported build, in the order of SiteIndex.
std::span<const HookSite> Sites();

// Names of the sites whose bytes differ from what is expected. `image` is the program as it is
// laid out in memory. A site that does not fit inside it counts as a mismatch.
std::vector<std::string> MismatchedSites(std::span<const uint8_t> image,
                                         std::span<const HookSite> sites);

}  // namespace remuda
