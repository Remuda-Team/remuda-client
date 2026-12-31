#include "client/hook_sites.h"

#include <algorithm>

namespace remuda {
namespace {

// Game version 1.0.42.49788435.
constexpr HookSite kSites[] = {
    // Runs once per frame.
    {"pre_update", 0x4721b0,
     {0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x20, 0x55, 0x56, 0x57, 0x48, 0x81, 0xec, 0xc0, 0x00,
      0x00}},
    // Checks an outgoing packet and returns without sending it.
    {"send_packet", 0x450470,
     {0x48, 0x89, 0x5c, 0x24, 0x18, 0x48, 0x89, 0x6c, 0x24, 0x20, 0x41, 0x54, 0x41, 0x56, 0x41,
      0x57}},
    // Processes one incoming packet.
    {"unpack", 0x44df40,
     {0x48, 0x89, 0x54, 0x24, 0x10, 0x55, 0x56, 0x57, 0x41, 0x55, 0x41, 0x57, 0x48, 0x81, 0xec,
      0x70}},
    // Fetches the packets that have arrived and gives each one to unpack.
    {"receive", 0x44f2a0,
     {0x48, 0x89, 0x4c, 0x24, 0x08, 0x55, 0x53, 0x56, 0x57, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
      0x48}},
};
static_assert(std::size(kSites) == kSiteCount);

}  // namespace

std::span<const HookSite> Sites() { return kSites; }

std::vector<std::string> MismatchedSites(std::span<const uint8_t> image,
                                         std::span<const HookSite> sites) {
  std::vector<std::string> names;
  for (const HookSite& site : sites) {
    const size_t size = site.expected.size();
    const bool fits = site.rva <= image.size() && image.size() - site.rva >= size;
    if (!fits || !std::ranges::equal(image.subspan(site.rva, size), site.expected)) {
      names.emplace_back(site.name);
    }
  }
  return names;
}

}  // namespace remuda
