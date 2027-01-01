#include "engine/hook_sites.h"

#include <doctest/doctest.h>

#include <algorithm>

using namespace remuda;

namespace {
constexpr std::array<std::uint8_t, 16> kA{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
constexpr std::array<std::uint8_t, 16> kB{9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9};
const std::array<HookSite, 2> kTwo{{{"a", 0x10, kA}, {"b", 0x30, kB}}};

std::vector<std::uint8_t> GoodImage() {
  std::vector<std::uint8_t> image(0x40);
  std::ranges::copy(kA, image.begin() + 0x10);
  std::ranges::copy(kB, image.begin() + 0x30);
  return image;
}
}  // namespace

TEST_CASE("an image with the expected bytes has no mismatch") {
  CHECK(MismatchedSites(GoodImage(), kTwo).empty());
}

TEST_CASE("one wrong byte gives the name of the site") {
  auto image = GoodImage();
  image[0x3f] ^= 1;
  CHECK(MismatchedSites(image, kTwo) == std::vector<std::string>{"b"});
}

TEST_CASE("an image that is too small is refused") {
  CHECK(MismatchedSites(std::vector<std::uint8_t>(4), kTwo) == std::vector<std::string>{"a", "b"});
  auto cut = GoodImage();
  cut.pop_back();
  CHECK(MismatchedSites(cut, kTwo) == std::vector<std::string>{"b"});
}

TEST_CASE("each site of the game is outside the protected range") {
  REQUIRE(Sites().size() == kSiteCount);
  CHECK(std::string(Sites()[kWriteSave].name) == "write_save");
  CHECK(std::string(Sites()[kCloudSave].name) == "cloud_save");
  for (const HookSite& site : Sites()) CHECK(site.rva >= 0xfb000);
}
