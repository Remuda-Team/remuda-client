#include "launcher/json_lines.h"

#include <doctest/doctest.h>

using namespace remuda;

TEST_CASE("each line is one JSON object") {
  CHECK(StageLine("world") == "{\"stage\":\"world\"}\n");
  CHECK(ResultLine(3, "Other mods: a.asi.\n") == "{\"result\":3,\"text\":\"Other mods: a.asi.\"}\n");
}

TEST_CASE("text cannot leave its quotation marks") {
  CHECK(JsonText("a\"b\\c\nd") == "\"a\\\"b\\\\c\\u000ad\"");
  CHECK(JsonText("J\xC3\xBCrgen") == "\"J\xC3\xBCrgen\"");
}
