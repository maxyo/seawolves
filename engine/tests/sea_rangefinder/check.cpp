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
    in.rangeMax = 730.0f;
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
    // Each 200 m band 0.8 of the one before; 1000 m is the limit.
    REQUIRE(rf::Compress(150.0f) == Approx(150.0f));
    REQUIRE(rf::Compress(200.0f) == Approx(200.0f));
    REQUIRE(rf::Compress(300.0f) == Approx(280.0f));
    REQUIRE(rf::Compress(400.0f) == Approx(360.0f));
    REQUIRE(rf::Compress(1e6f) == Approx(1000.0f).margin(0.01));
    REQUIRE(rf::RoundUpRange(601.0f) == 800.0f);
    REQUIRE(rf::RoundUpRange(600.0f) == 600.0f);
}

TEST_CASE("sea_rangefinder.layout")
{
    // On the dial: its half size 0.34375 of the picture, the clip line that far over its centre and 4 s more.
    const rf::Layout dial = rf::MakeLayout(1920.0f, 1080.0f, 1.0f, rf::Rect{900.0f, 900.0f, 1020.0f, 1020.0f}, {}, {});
    REQUIRE(dial.s == Approx(1.2f));
    REQUIRE(dial.x0 == Approx(960.0f));
    REQUIRE(dial.dialHalfW == Approx(41.25f));
    REQUIRE(dial.clipY == Approx(960.0f - 41.25f - 4.8f));
    REQUIRE(dial.originY == Approx(dial.clipY + 6.0f * 1.2f));
    // No dial: the charge panel's centre; neither: 200 s over the bottom.
    const rf::Layout charge =
        rf::MakeLayout(1280.0f, 720.0f, 1.0f, {}, glm::vec2(640.0f, 650.0f), glm::vec2(80.0f, 80.0f));
    REQUIRE(charge.clipY == Approx(650.0f - 27.5f - charge.s * 4.0f));
    const rf::Layout none = rf::MakeLayout(1280.0f, 720.0f, 1.5f, {}, {}, {});
    REQUIRE(none.s == Approx(1280.0f / 1920.0f * 1.5f * 1.2f));
    REQUIRE(none.clipY == Approx(720.0f - none.s * 200.0f));
}

TEST_CASE("sea_rangefinder.arcs")
{
    const rf::Output out = rf::Build(Board());
    REQUIRE(!out.triangles.empty());
    // every 200 m to the rounded range, the range itself and the farthest flight; the near limit has no label
    for (const char *text : {"200", "400", "600", "800", "730"})
        REQUIRE(HasLabel(out, text));
    REQUIRE(!HasLabel(out, "90"));
    REQUIRE(out.textScale == Approx(1.2f * 12.0f / 20.0f));
    // below the clip line over the dial only the plate's shadow
    const float clip = Board().layout.clipY;
    for (const auto &v : out.triangles)
        if (v.y > clip + 0.001f)
            REQUIRE((v.color & 0xFFFFFF) == 0x081014);
}

TEST_CASE("sea_rangefinder.close_arcs_fade")
{
    // 800 m (the rounded range) and the flight's 790 m nearly meet: the later one fades.
    rf::Input in = Board();
    in.rangeMax = 790.0f;
    const rf::Output out = rf::Build(in);
    uint32_t label800 = 0, label790 = 0;
    for (const auto &l : out.labels)
    {
        if (l.text == "800")
            label800 = l.color;
        if (l.text == "790")
            label790 = l.color;
    }
    REQUIRE(label790 >> 24 == 0xbe);
    REQUIRE((label800 >> 24) < 0x40);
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
