#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace remuda {

// SHA-256 of a file in lowercase hex. Nothing if the file cannot be read.
std::optional<std::string> Sha256File(const std::filesystem::path& path);

// True only for the SHA-256 of RDR.exe 1.0.42.49788435.
bool IsSupportedBuild(std::string_view sha256);

}  // namespace remuda
