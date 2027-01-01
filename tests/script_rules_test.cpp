#include "engine/script_rules.h"

#include <doctest/doctest.h>

using namespace remuda;

TEST_CASE("the scripts of the open world start") {
  for (const char* name :
       {"scripting/DesignerDefined/Player", "scripting/DesignerDefined/UI/FuiEventMonitor", "init/rdr2init_each_load",
        "scripting/DesignerDefined/short_update_thread", "scripting/DesignerDefined/medium_update_thread",
        "scripting/DesignerDefined/long_update_thread", "$/content/frontier/pr_frontier", "init/rdr2init_gringo_fro",
        "$/content/frontier/cholla_springs/chollasprings", "$/content/frontier/cholla_springs/armadillo/armadillo",
        "$/content/init/pop/arm_population", "ArmadilloVol", "ChollaSpringsVol"}) {
    CAPTURE(name);
    CHECK(RuleFor(name) == ScriptAnswer::Start);
  }
}

TEST_CASE("the first mission gets the id of the region") {
  CHECK(RuleFor("$/content/frontier/missions/intro01/intro01") == ScriptAnswer::FirstMission);
}

TEST_CASE("events, other missions and unknown scripts do not start") {
  for (const char* name : {"$/content/ambient/town/beat_duel_rude", "$/content/Ambient/PointOfInterest/event_wanted_poster",
                           "$/content/frontier/missions/intro02/intro02", "new_script", "intro01", "Player", ""}) {
    CAPTURE(name);
    CHECK(RuleFor(name) == ScriptAnswer::Refuse);
  }
}

TEST_CASE("the game writes the same path in different ways") {
  CHECK(RuleFor("$\\content\\frontier\\PR_Frontier") == ScriptAnswer::Start);
  CHECK(RuleFor("$/content/frontier/missions/INTRO01/intro01") == ScriptAnswer::FirstMission);
  CHECK(RuleFor("short_update_thread") == ScriptAnswer::Refuse);
}
