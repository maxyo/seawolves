#include "passing_lines.hpp"

#include <catch2/catch.hpp>

using Lines = std::vector<PassingLine>;

TEST_CASE("each passing line of the game is told once")
{
    PassingLines lines;
    CHECK(lines.Update({}).empty());
    CHECK(lines.Update({{"a", ""}}) == Lines{{"a", ""}});
    CHECK(lines.Update({{"a", ""}}).empty());
    CHECK(lines.Update({{"a", ""}, {"b", ""}, {"c", ""}}) == Lines{{"b", ""}, {"c", ""}});
    CHECK(lines.Update({{"b", ""}, {"c", ""}}).empty());             // the first left
    CHECK(lines.Update({{"c", ""}, {"d", ""}}) == Lines{{"d", ""}}); // one left as another came
    CHECK(lines.Update({{"d", ""}, {"d", ""}}) == Lines{{"d", ""}}); // the same words again are another line
    CHECK(lines.Update({}).empty());
    CHECK(lines.Update({{"d", ""}}) == Lines{{"d", ""}});
    CHECK(lines.Update({{"d", "skills/sailing"}}) == Lines{{"d", "skills/sailing"}}); // the words with another picture
    CHECK(lines.Update({{"e", ""}, {"f", ""}}) == Lines{{"e", ""}, {"f", ""}});       // all of them changed
}
