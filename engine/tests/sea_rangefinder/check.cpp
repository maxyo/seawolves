#include "aim_rangefinder.hpp"

#include <catch2/catch.hpp>

#include <algorithm>

namespace rf = storm::sea_ai::rangefinder;

namespace
{
rf::Input Board()
{
    rf::Input in;
    in.screenW = 1920.0f;
    in.screenH = 1080.0f;
    in.layout = rf::MakeLayout(1920.0f, 1080.0f, 1.0f, rf::Rect{900.0f, 900.0f, 1020.0f, 1020.0f}, {}, {});
    in.halfZone = 0.5f;
    in.halfWidth = 8.0f;
    in.centre = {0.0f, 0.0f};
    in.axis = {1.0f, 0.0f};
    in.rangeMax = 680.0f;
    in.rangeMin = 90.0f;
    in.rangeChart = 700.0f;
    in.aim = {400.0f, 0.0f};
    in.fontHeight = 20;
    in.textWidth = [](const std::string &text, float) { return static_cast<float>(text.size()) * 10.0f; };
    return in;
}

bool HasLabel(const rf::Output &out, const std::string &text)
{
    return std::any_of(out.labels.begin(), out.labels.end(), [&](const rf::Label &l) { return l.text == text; });
}
} // namespace

TEST_CASE("sea_rangefinder.compress")
{
    // Each 250 m band 0.75 of the one before; 1000 m is the limit.
    REQUIRE(rf::Compress(150.0f) == Approx(150.0f));
    REQUIRE(rf::Compress(250.0f) == Approx(250.0f));
    REQUIRE(rf::Compress(375.0f) == Approx(343.75f));
    REQUIRE(rf::Compress(500.0f) == Approx(437.5f));
    REQUIRE(rf::Compress(1e6f) == Approx(1000.0f).margin(0.01));
    REQUIRE(rf::RoundUpRange(751.0f) == 1000.0f);
    REQUIRE(rf::RoundUpRange(750.0f) == 750.0f);
}

TEST_CASE("sea_rangefinder.layout")
{
    // On the dial: its ring's half size 0.34375 of the picture (the game's dial picture), the clip line that far over
    // its centre and 5 s more; the chart's own scale 1.15 of the HUD's, its board's base 24 m under the line.
    const rf::Layout dial = rf::MakeLayout(1920.0f, 1080.0f, 1.0f, rf::Rect{900.0f, 900.0f, 1020.0f, 1020.0f}, {}, {});
    REQUIRE(dial.s == Approx(1.15f));
    REQUIRE(dial.x0 == Approx(960.0f));
    REQUIRE(dial.dialHalfW == Approx(41.25f));
    REQUIRE(dial.clipY == Approx(960.0f - 41.25f - 5.75f));
    REQUIRE(dial.originY == Approx(dial.clipY + 24.0f * 0.28f * 1.15f));
    // No dial: the charge panel's centre; neither: 190 s over the bottom.
    const rf::Layout charge =
        rf::MakeLayout(1280.0f, 720.0f, 1.0f, {}, glm::vec2(640.0f, 650.0f), glm::vec2(80.0f, 80.0f));
    REQUIRE(charge.clipY == Approx(650.0f - 27.5f - charge.s * 5.0f));
    const rf::Layout none = rf::MakeLayout(1280.0f, 720.0f, 1.5f, {}, {}, {});
    REQUIRE(none.s == Approx(1280.0f / 1920.0f * 1.5f * 1.15f));
    REQUIRE(none.clipY == Approx(720.0f - none.s * 190.0f));
}

TEST_CASE("sea_rangefinder.arcs")
{
    const rf::Output out = rf::Build(Board());
    REQUIRE(!out.triangles.empty());
    // every 250 m to the rounded range, the range itself and the farthest flight; the near limit has no label
    for (const char *text : {"250", "500", "750", "680"})
        REQUIRE(HasLabel(out, text));
    REQUIRE(!HasLabel(out, "90"));
    REQUIRE(out.textScale == Approx(1.15f * 12.0f / 20.0f));
    // below the clip line over the dial only the plate's shadow (the plate's night blue)
    const float clip = Board().layout.clipY;
    for (const auto &v : out.triangles)
        if (v.y > clip + 0.001f)
            REQUIRE((v.color & 0xFFFFFF) == 0x0b1a26);
}

TEST_CASE("sea_rangefinder.close_arcs_fade")
{
    // 750 m (the rounded range) and the flight's 740 m nearly meet: the later one fades, the first keeps its amber's
    // alpha.
    rf::Input in = Board();
    in.rangeMax = 740.0f;
    const rf::Output out = rf::Build(in);
    uint32_t label750 = 0, label740 = 0;
    for (const auto &l : out.labels)
    {
        if (l.text == "750")
            label750 = l.color;
        if (l.text == "740")
            label740 = l.color;
    }
    REQUIRE(label740 >> 24 == 0xc8);
    REQUIRE((label750 >> 24) < 0x40);
}

TEST_CASE("sea_rangefinder.ships_fade_outside")
{
    rf::Input in = Board();
    in.ships = {{{300.0f, 0.0f}, 0.0f, 0xFFFF0000}, {{-300.0f, 0.0f}, 0.0f, 0xFF00FF00}};
    const size_t without = rf::Build(Board()).triangles.size();
    const rf::Output out = rf::Build(in);
    // the ship ahead is drawn, the one behind the board is out of the chart: one arrow more
    REQUIRE(out.triangles.size() == without + 3);
    bool red = false;
    for (const auto &v : out.triangles)
        red = red || (v.color & 0xFFFFFF) == 0xFF0000;
    REQUIRE(red);
}

TEST_CASE("sea_rangefinder.fort_clusters")
{
    const std::vector<glm::vec2> cannons{{0.0f, 0.0f}, {140.0f, 0.0f}, {280.0f, 0.0f}, {600.0f, 0.0f}};
    const auto clusters = rf::FortClusters(cannons);
    REQUIRE(clusters.size() == 2);
    REQUIRE(clusters[0].size() == 3);
    REQUIRE(clusters[1] == std::vector<uint32_t>{3});
}

TEST_CASE("sea_rangefinder.nothing_to_chart")
{
    rf::Input in = Board();
    in.halfZone = 0.0f;
    REQUIRE(rf::Build(in).triangles.empty());
    in = Board();
    in.rangeChart = 0.0f;
    REQUIRE(rf::Build(in).triangles.empty());
}
