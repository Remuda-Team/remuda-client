#include "launcher/json_lines.h"

#include <format>

namespace remuda {

std::string JsonText(std::string_view text) {
  std::string result = "\"";
  for (const char letter : text) {
    if (letter == '"' || letter == '\\') {
      result += '\\';
      result += letter;
    } else if (static_cast<unsigned char>(letter) < 0x20) {
      result += std::format("\\u{:04x}", static_cast<unsigned>(letter));
    } else {
      result += letter;
    }
  }
  return result + '"';
}

std::string StageLine(std::string_view stage) { return std::format("{{\"stage\":{}}}\n", JsonText(stage)); }

std::string ServerLine(std::string_view name, int players, int slots) {
  return std::format("{{\"server\":{},\"players\":{},\"slots\":{}}}\n", JsonText(name), players, slots);
}

std::string ResultLine(int code, std::string_view text) {
  while (!text.empty() && text.back() == '\n') text.remove_suffix(1);
  return std::format("{{\"result\":{},\"text\":{}}}\n", code, JsonText(text));
}

}  // namespace remuda
