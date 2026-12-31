#include "core/build_id.h"

#include <doctest/doctest.h>

#include <fstream>

using namespace remuda;

namespace {
std::filesystem::path WriteTemp(const wchar_t* name, const std::string& content) {
  auto path = std::filesystem::temp_directory_path() / name;
  std::ofstream(path, std::ios::binary) << content;
  return path;
}
}  // namespace

TEST_CASE("hashes a file whose name has spaces and accents") {
  auto path = WriteTemp(L"remuda t\u00e9st file.bin", "abc");
  CHECK(Sha256File(path) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  std::filesystem::remove(path);
}

TEST_CASE("hashes a file larger than one read") {
  // Published SHA-256 test vector: one million times the letter a, here in a 1,000,000 byte file.
  auto path = WriteTemp(L"remuda million.bin", std::string(1000000, 'a'));
  CHECK(Sha256File(path) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
  std::filesystem::remove(path);
}

TEST_CASE("a missing file or a folder gives nothing") {
  CHECK(Sha256File("remuda-no-such-file.bin") == std::nullopt);
  CHECK(Sha256File(std::filesystem::temp_directory_path()) == std::nullopt);
}

TEST_CASE("only the known build is supported") {
  CHECK(IsSupportedBuild("cc27983d9b9183ad32bf9f12d234a3b76ced27d32cce054279895d65e765b2c5"));
  CHECK_FALSE(IsSupportedBuild("cc27983d"));
  CHECK_FALSE(IsSupportedBuild(""));
}
