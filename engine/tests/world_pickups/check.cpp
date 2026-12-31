// A place's pickup points (resource/ini/pickups/<location>.json) from the file to the object the scripts read.
#include "world_pickups.hpp"

#include "core_fake.hpp"
#include "placement.hpp"

#include <catch2/catch.hpp>

using namespace storm;

namespace
{
constexpr const char *kFile = R"({"version": 1, "points": [
    {"id": "a-1", "items": ["potion", "map"], "position": [1, 2, 3], "respawnHours": 168, "rotation": [0, 90, 0],
     "scale": [1, 2, 1]},
    {"id": "b-2", "items": ["coin"], "position": [4, 5, 6], "rotation": [0, 0, 0], "scale": [1, 1, 1],
     "respawnHours": 0}]})";

float number(const ATTRIBUTES &at, const char *vector, const char *axis)
{
    return at.GetAttributeClass(vector)->GetAttributeAsFloat(axis);
}
} // namespace

TEST_CASE("pickup points reach the scripts as locators with items")
{
    scene_data::Report report;
    const auto points = scene_data::ParseWorldPickups(kFile, report);
    REQUIRE(report.ok());
    CHECK(report.unknown_keys.empty());
    REQUIRE(points.size() == 2);

    test::Scripts scripts;
    ATTRIBUTES &into = *scripts.variable("points", VAR_OBJECT).GetAClass();
    into.SetAttribute("stale", "1"); // of the place before
    location::WriteWorldPickups(points, into);
    REQUIRE(into.GetAttributesNum() == 2);
    const ATTRIBUTES &first = *into.GetAttributeClass("a-1");
    CHECK(first.GetAttributeAsFloat("x") == 1.0f);
    CHECK(first.GetAttributeAsFloat("y") == 2.0f);
    CHECK(first.GetAttributeAsFloat("z") == 3.0f);
    CHECK(first.GetAttributeAsDword("respawnHours") == 168);
    // A quarter turn about y: the object's front looks along x; its height is doubled.
    CHECK(number(first, "vz", "x") == Approx(1.0f));
    CHECK(number(first, "vz", "z") == Approx(0.0f).margin(1e-5));
    CHECK(number(first, "vx", "z") == Approx(-1.0f));
    CHECK(number(first, "vy", "y") == Approx(2.0f));
    const ATTRIBUTES &items = *first.GetAttributeClass("items");
    REQUIRE(items.GetAttributesNum() == 2);
    CHECK(items.GetAttributeClass(0u)->GetValue() == "potion");
    CHECK(items.GetAttributeClass(1u)->GetValue() == "map");

    location::WriteWorldPickups({}, into);
    CHECK(into.GetAttributesNum() == 0);
}

TEST_CASE("a malformed pickup point is left out")
{
    for (const auto &[from, to] : {std::pair{"\"b-2\"", "\"a-1\""}, std::pair{"[\"coin\"]", "[]"},
                                   std::pair{"[4, 5, 6]", "[4, 5]"}, std::pair{"[1, 1, 1]", "[0, 1, 1]"}})
    {
        std::string bad = kFile;
        bad.replace(bad.find(from), std::strlen(from), to);
        scene_data::Report report;
        CHECK(scene_data::ParseWorldPickups(bad, report).size() == 1);
        CHECK_FALSE(report.ok());
    }
}
