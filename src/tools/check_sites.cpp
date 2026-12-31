// Compares the hook sites with a game program on disk. Reads the file and changes nothing.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "client/hook_sites.h"

namespace {

template <typename T>
bool ReadAt(std::span<const uint8_t> file, size_t offset, T& out) {
  if (offset > file.size() || file.size() - offset < sizeof(T)) return false;
  std::memcpy(&out, file.data() + offset, sizeof(T));
  return true;
}

// Lays the file out as it would be in memory, but only as far as `size` bytes.
std::vector<uint8_t> LayOut(std::span<const uint8_t> file, size_t size) {
  IMAGE_DOS_HEADER dos{};
  IMAGE_NT_HEADERS64 nt{};
  if (!ReadAt(file, 0, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 0) return {};
  const size_t ntOffset = static_cast<size_t>(dos.e_lfanew);
  if (!ReadAt(file, ntOffset, nt) || nt.Signature != IMAGE_NT_SIGNATURE) return {};

  std::vector<uint8_t> image(size);
  const size_t first = ntOffset + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) +
                       nt.FileHeader.SizeOfOptionalHeader;
  for (size_t i = 0; i < nt.FileHeader.NumberOfSections; ++i) {
    IMAGE_SECTION_HEADER section{};
    if (!ReadAt(file, first + i * sizeof(section), section)) return {};
    const size_t from = section.PointerToRawData;
    const size_t to = section.VirtualAddress;
    if (from >= file.size() || to >= image.size()) continue;
    const size_t count = std::min({static_cast<size_t>(section.SizeOfRawData),
                                   file.size() - from, image.size() - to});
    std::memcpy(image.data() + to, file.data() + from, count);
  }
  return image;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  if (argc != 2) {
    std::fputs("usage: remuda-check-sites <path to RDR.exe>\n", stderr);
    return 2;
  }
  std::ifstream stream(std::filesystem::path(argv[1]), std::ios::binary);
  const std::vector<uint8_t> file{std::istreambuf_iterator<char>(stream), {}};

  size_t end = 0;
  for (const auto& site : remuda::Sites()) end = std::max(end, site.rva + site.expected.size());
  const std::vector<uint8_t> image = LayOut(file, end);
  if (image.empty()) {
    std::fputs("This file could not be read as a 64-bit program.\n", stderr);
    return 2;
  }

  const auto bad = remuda::MismatchedSites(image, remuda::Sites());
  for (const auto& site : remuda::Sites()) {
    const bool isBad = std::ranges::find(bad, site.name) != bad.end();
    std::printf("%s %s\n", site.name, isBad ? "MISMATCH" : "ok");
  }
  return bad.empty() ? 0 : 1;
}
