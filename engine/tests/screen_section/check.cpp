#include "screen_section.hpp"

#include <catch2/catch.hpp>

#include <initializer_list>

namespace
{
std::string Pick(int w, int h)
{
    // CL's interfaces.ini, in its order
    storm::xi::ScreenSectionPick pick(static_cast<float>(w) / static_cast<float>(h));
    for (const char *section :
         {"COMMON", "XBOX_SCREEN", "PC_SCREEN_3:2", "PC_SCREEN_4:3", "PC_SCREEN_5:4", "PC_SCREEN_16:9",
          "PC_SCREEN_16:10", "PC_SCREEN_21:9", "PC_SCREEN_32:9", "PC_SCREEN_43:18", "PC_SCREEN"})
        pick.Offer(section);
    return pick.Section();
}
} // namespace

TEST_CASE("screen_section.ratio_within_three_percent")
{
    REQUIRE(Pick(1024, 768) == "PC_SCREEN_4:3");
    REQUIRE(Pick(1920, 1080) == "PC_SCREEN_16:9");
    REQUIRE(Pick(1366, 768) == "PC_SCREEN_16:9");
    REQUIRE(Pick(1280, 1024) == "PC_SCREEN_5:4");
    // 10:7 is within 3 % of none: the plain section
    REQUIRE(Pick(2000, 1400) == "PC_SCREEN");
}

TEST_CASE("screen_section.nearest_of_overlapping")
{
    // 2.38 is within 3 % of both 21:9 (2.333) and 43:18 (2.389): the nearer, though 21:9 comes first
    REQUIRE(Pick(2380, 1000) == "PC_SCREEN_43:18");
    REQUIRE(Pick(2340, 1000) == "PC_SCREEN_21:9");
}

TEST_CASE("screen_section.ratio_of_name")
{
    REQUIRE(storm::xi::ScreenSectionRatio("PC_SCREEN_16:10") == Approx(1.6f));
    REQUIRE_FALSE(storm::xi::ScreenSectionRatio("PC_SCREEN"));
    REQUIRE_FALSE(storm::xi::ScreenSectionRatio("XBOX_SCREEN"));
}
