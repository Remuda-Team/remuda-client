#include "core/build_id.h"

#include <windows.h>

#include <bcrypt.h>

#include <array>
#include <memory>
#include <vector>

namespace remuda {
namespace {

// 1.0.42.49788435, Steam.
constexpr std::array<std::string_view, 1> kSupportedBuilds = {
    "cc27983d9b9183ad32bf9f12d234a3b76ced27d32cce054279895d65e765b2c5",
};

struct HandleCloser {
  void operator()(HANDLE handle) const { CloseHandle(handle); }
};
struct HashCloser {
  void operator()(BCRYPT_HASH_HANDLE hash) const { BCryptDestroyHash(hash); }
};

}  // namespace

std::optional<std::string> Sha256File(const std::filesystem::path& path) {
  HANDLE raw = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
  if (raw == INVALID_HANDLE_VALUE) return std::nullopt;
  std::unique_ptr<void, HandleCloser> file(raw);

  BCRYPT_HASH_HANDLE rawHash = nullptr;
  if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &rawHash, nullptr, 0, nullptr, 0, 0) < 0) {
    return std::nullopt;
  }
  std::unique_ptr<void, HashCloser> hash(rawHash);

  std::vector<UCHAR> buffer(1 << 20);
  for (;;) {
    DWORD read = 0;
    if (!ReadFile(file.get(), buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr)) {
      return std::nullopt;
    }
    if (read == 0) break;
    if (BCryptHashData(hash.get(), buffer.data(), read, 0) < 0) return std::nullopt;
  }

  std::array<UCHAR, 32> digest{};
  if (BCryptFinishHash(hash.get(), digest.data(), static_cast<ULONG>(digest.size()), 0) < 0) {
    return std::nullopt;
  }

  constexpr char kHex[] = "0123456789abcdef";
  std::string text;
  text.reserve(digest.size() * 2);
  for (UCHAR byte : digest) {
    text += kHex[byte >> 4];
    text += kHex[byte & 15];
  }
  return text;
}

bool IsSupportedBuild(std::string_view sha256) {
  for (std::string_view known : kSupportedBuilds) {
    if (known == sha256) return true;
  }
  return false;
}

}  // namespace remuda
