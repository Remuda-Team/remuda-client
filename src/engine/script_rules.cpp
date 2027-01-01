#include "engine/script_rules.h"

#include <algorithm>
#include <array>

namespace remuda {
namespace {
constexpr std::string_view kFirstMission = "$/content/frontier/missions/intro01/intro01";
constexpr std::array<std::string_view, 13> kWorld{
    "scripting/designerdefined/player",
    "scripting/designerdefined/ui/fuieventmonitor",
    "init/rdr2init_each_load",
    "scripting/designerdefined/short_update_thread",
    "scripting/designerdefined/medium_update_thread",
    "scripting/designerdefined/long_update_thread",
    "$/content/frontier/pr_frontier",
    "init/rdr2init_gringo_fro",
    "$/content/frontier/cholla_springs/chollasprings",
    "$/content/frontier/cholla_springs/armadillo/armadillo",
    "$/content/init/pop/arm_population",
    "armadillovol",
    "chollaspringsvol",
};

char Plain(char c) {
  if (c == '\\') return '/';
  return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}
bool SamePath(std::string_view name, std::string_view plain) {
  return std::ranges::equal(name, plain, {}, Plain);
}
}  // namespace

ScriptAnswer RuleFor(std::string_view name) {
  if (SamePath(name, kFirstMission)) return ScriptAnswer::FirstMission;
  return std::ranges::any_of(kWorld, [&](std::string_view allowed) { return SamePath(name, allowed); }) ? ScriptAnswer::Start
                                                                                                      : ScriptAnswer::Refuse;
}

}  // namespace remuda
