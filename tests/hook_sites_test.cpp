#include "client/hook_sites.h"

#include <doctest/doctest.h>

using namespace remuda;

namespace {
constexpr std::array<uint8_t, 16> kFirst = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
constexpr std::array<uint8_t, 16> kSecond = {21, 22, 23, 24, 25, 26, 27, 28,
                                             29, 30, 31, 32, 33, 34, 35, 36};
constexpr HookSite kTwoSites[] = {{"a", 8, kFirst}, {"b", 48, kSecond}};

// Ends exactly where site b ends.
std::vector<uint8_t> GoodImage() {
  std::vector<uint8_t> image(64);
  std::copy(kFirst.begin(), kFirst.end(), image.begin() + 8);
  std::copy(kSecond.begin(), kSecond.end(), image.begin() + 48);
  return image;
}
}  // namespace

TEST_CASE("a matching image has no mismatches") {
  CHECK(MismatchedSites(GoodImage(), kTwoSites).empty());
}

TEST_CASE("one changed byte names only that site") {
  auto image = GoodImage();
  image[63] ^= 1;
  CHECK(MismatchedSites(image, kTwoSites) == std::vector<std::string>{"b"});
}

TEST_CASE("a site that does not fit in the image is a mismatch") {
  auto image = GoodImage();
  image.pop_back();
  CHECK(MismatchedSites(image, kTwoSites) == std::vector<std::string>{"b"});
  CHECK(MismatchedSites({}, kTwoSites) == std::vector<std::string>{"a", "b"});

  constexpr HookSite farAway[] = {{"far", 0xFFFFFFFF, kFirst}};
  CHECK(MismatchedSites(image, farAway) == std::vector<std::string>{"far"});
}
