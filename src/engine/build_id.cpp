#include "engine/build_id.h"

#include <windows.h>
#include <bcrypt.h>

#include <array>
#include <fstream>
#include <vector>

namespace remuda {
namespace {
constexpr std::string_view kSupported = "cc27983d9b9183ad32bf9f12d234a3b76ced27d32cce054279895d65e765b2c5";

struct Hash {
  BCRYPT_HASH_HANDLE handle = nullptr;
  Hash() { BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &handle, nullptr, 0, nullptr, 0, 0); }
  ~Hash() {
    if (handle) BCryptDestroyHash(handle);
  }
  Hash(const Hash&) = delete;
  Hash& operator=(const Hash&) = delete;
};
}  // namespace

std::optional<std::string> Sha256File(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  Hash hash;
  if (!file || !hash.handle) return std::nullopt;

  std::vector<char> buffer(256 * 1024);
  do {
    file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    const auto count = static_cast<ULONG>(file.gcount());
    if (BCryptHashData(hash.handle, reinterpret_cast<PUCHAR>(buffer.data()), count, 0) != 0) return std::nullopt;
  } while (file);
  if (!file.eof()) return std::nullopt;

  std::array<UCHAR, 32> digest{};
  if (BCryptFinishHash(hash.handle, digest.data(), static_cast<ULONG>(digest.size()), 0) != 0) return std::nullopt;
  constexpr char kHex[] = "0123456789abcdef";
  std::string text;
  for (const UCHAR byte : digest) {
    text += kHex[byte >> 4];
    text += kHex[byte & 15];
  }
  return text;
}

bool IsSupportedBuild(std::string_view sha256) { return sha256 == kSupported; }

}  // namespace remuda
