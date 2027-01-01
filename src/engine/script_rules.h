#pragma once

#include <string_view>

namespace remuda {

enum class ScriptAnswer {
  Start,         // the game starts the script
  Refuse,        // the script does not start, and the game gets the id 0
  FirstMission,  // does not start. The game gets the id of the region script, because it asks again after the id 0
};

// The answer when a script of the game asks to start another script. Only the scripts of the open world start.
ScriptAnswer RuleFor(std::string_view name);

}  // namespace remuda
