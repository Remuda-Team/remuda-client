// Compares the hook sites with RDR.exe on the disk. It only reads the file.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include "engine/build_id.h"
#include "engine/hook_sites.h"

namespace {
// Gives the program as it is in memory. Empty if the file is not a 64-bit program.
std::vector<std::uint8_t> MapImage(const std::vector<std::uint8_t>& file) {
  IMAGE_DOS_HEADER dos{};
  IMAGE_NT_HEADERS64 nt{};
  if (file.size() < sizeof dos) return {};
  std::memcpy(&dos, file.data(), sizeof dos);
  if (dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 0) return {};
  const auto header = static_cast<std::size_t>(dos.e_lfanew);
  if (header + sizeof nt > file.size()) return {};
  std::memcpy(&nt, file.data() + header, sizeof nt);
  if (nt.Signature != IMAGE_NT_SIGNATURE || nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return {};

  std::vector<std::uint8_t> image(nt.OptionalHeader.SizeOfImage);
  std::size_t at = header + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) + nt.FileHeader.SizeOfOptionalHeader;
  for (int i = 0; i < nt.FileHeader.NumberOfSections; ++i, at += sizeof(IMAGE_SECTION_HEADER)) {
    IMAGE_SECTION_HEADER section{};
    if (at + sizeof section > file.size()) return {};
    std::memcpy(&section, file.data() + at, sizeof section);
    if (section.PointerToRawData >= file.size() || section.VirtualAddress >= image.size()) continue;
    const std::size_t size = std::min({static_cast<std::size_t>(section.SizeOfRawData), file.size() - section.PointerToRawData,
                                       image.size() - section.VirtualAddress});
    std::memcpy(image.data() + section.VirtualAddress, file.data() + section.PointerToRawData, size);
  }
  return image;
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
  if (argc != 2) {
    std::puts("Usage: remuda-check-sites <path of RDR.exe>");
    return 2;
  }
  const std::filesystem::path path = argv[1];
  const auto hash = remuda::Sha256File(path);
  if (!hash) {
    std::puts("The file cannot be read.");
    return 2;
  }
  std::printf("build %s\n", remuda::IsSupportedBuild(*hash) ? "ok" : "NOT SUPPORTED");

  std::ifstream stream(path, std::ios::binary);
  const std::vector<std::uint8_t> file{std::istreambuf_iterator<char>(stream), {}};
  const auto image = MapImage(file);
  const auto wrong = remuda::MismatchedSites(image, remuda::Sites());
  for (const auto& site : remuda::Sites()) {
    std::printf("%s %s\n", site.name, std::ranges::count(wrong, site.name) ? "DIFFERENT" : "ok");
  }
  return wrong.empty() && remuda::IsSupportedBuild(*hash) ? 0 : 1;
}
