#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace remuda {

// SHA-256 of a file as lowercase hex, or nothing if it cannot be read.
std::optional<std::string> Sha256File(const std::filesystem::path& path);

// True for the game builds Remuda knows how to load into.
bool IsSupportedBuild(std::string_view sha256);

}  // namespace remuda
