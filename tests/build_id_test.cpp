#include "engine/build_id.h"

#include <doctest/doctest.h>

#include <fstream>

#include "temp_dir.h"

using namespace remuda;

TEST_CASE("the hash of a file with an accent in its name is correct") {
  TempDir dir;
  const auto path = dir.path / L"t\u00e9st file.bin";
  std::ofstream(path, std::ios::binary) << "abc";
  CHECK(Sha256File(path) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST_CASE("a file larger than the read buffer has the correct hash") {
  TempDir dir;
  const auto path = dir.path / "million.bin";
  // The standard SHA-256 test vector: one million times the letter a.
  std::ofstream(path, std::ios::binary) << std::string(1'000'000, 'a');
  CHECK(Sha256File(path) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE("a file that does not exist has no hash") {
  TempDir dir;
  CHECK(Sha256File(dir.path / "nothing.bin") == std::nullopt);
}

TEST_CASE("only the known build is supported") {
  CHECK(IsSupportedBuild("cc27983d9b9183ad32bf9f12d234a3b76ced27d32cce054279895d65e765b2c5"));
  CHECK_FALSE(IsSupportedBuild("cc27983d9b9183ad32bf9f12d234a3b76ced27d32cce054279895d65e765b2c6"));
  CHECK_FALSE(IsSupportedBuild("cc27983d"));
  CHECK_FALSE(IsSupportedBuild(""));
}
