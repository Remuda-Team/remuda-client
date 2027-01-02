#pragma once

#include <string>
#include <string_view>

namespace remuda {

// The output for the launcher window. Each line is one JSON object and ends with a new line.
std::string JsonText(std::string_view text);  // with quotation marks
std::string StageLine(std::string_view stage);
std::string ServerLine(std::string_view name, int players, int slots);
std::string ResultLine(int code, std::string_view text);

}  // namespace remuda
