#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace remuda {

// A function of the game that Remuda hooks or calls, and the bytes that must be there.
struct HookSite {
  const char* name;
  std::uint32_t rva;
  std::array<std::uint8_t, 16> expected;
};

enum SiteIndex : std::size_t { kPreUpdate, kSendPacket, kUnpack, kWriteSave, kCloudSave,
  // For the direct start. Remuda calls most of them and hooks the script and save requests.
  kMapGraphics, kResetGame, kStartScript, kSaveGame, kHardSave, kSoftSave, kGetPlayer, kTeleport, kReleasePlace,
  kCutsceneMode, kFadeIn, kShowMessage, kShowTip, kShowTipFormat, kKillActor,
  // For the session.
  kDoCmd, kHost, kHostSession, kStartMultiplayer, kSiteCount };

// The sites for game build 1.0.42, in the order of SiteIndex.
std::span<const HookSite> Sites();

// The names of the sites whose bytes are different, or that are outside the image.
std::vector<std::string> MismatchedSites(std::span<const std::uint8_t> image, std::span<const HookSite> sites);

}  // namespace remuda
