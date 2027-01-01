// The cannon range overlay's shades, the aiming camera's limits and the broadside aim's crosshair.
#include "cannons_range.hpp"
#include "cannon_aim.hpp"
#include "fire_camera_view.hpp"

#include <catch2/catch.hpp>

using storm::sea_ai::CannonsRange;

TEST_CASE("the range overlay: the ready tint, a reloading board's smoothed blink, the night's share")
{
    using namespace storm::sea_ai;
    CannonsRange range{{0, 0x19FFFFFF, 0}, 0x4BFF0000, 2.0f, 1.0f, true};
    REQUIRE(range.Shown());
    CannonSectorSettings s;
    s.reloading_color = {1.0f, 0.0f, 0.0f, 1.0f};
    REQUIRE(range.BoardColor(s, true, 0.5f) == s.ready_color);
    REQUIRE(range.Blink(0.0f) == 0.0f);
    REQUIRE(range.Blink(1.0f) == Approx(0.5f)); // half way up the rise, smoothed
    REQUIRE(range.Blink(2.0f) == Approx(1.0f));
    REQUIRE(range.Blink(2.5f) == Approx(0.5f));
    REQUIRE(range.BoardColor(s, false, 2.0f)[3] == Approx(75.0f * 0.010055305f));
    range.gate[1] = 0;
    REQUIRE_FALSE(range.Shown()); // the first three colours clear: nothing shows
    REQUIRE(NightAmount(3.0f) == 1.0f);
    REQUIRE(NightAmount(12.0f) == 0.0f);
    REQUIRE(NightAmount(19.5f) == Approx(0.5f));

    std::string error;
    const auto parsed = ParseCannonSectorSettings(R"({"arc_spacing": 150, "ready_color": [0.5, 0.25, 0.125]})", error);
    REQUIRE(parsed);
    REQUIRE(parsed->arc_spacing == 150.0f);
    REQUIRE(parsed->ready_color[3] == 1.0f);
    REQUIRE(parsed->dash_gap == 5.28f);
    REQUIRE_FALSE(ParseCannonSectorSettings(R"({"sector_hidden_angle": 95})", error));

    // the target marker is drawn only for a file that has the block, whose values are checked like the others
    REQUIRE_FALSE(parsed->target_marker);
    const auto marked = ParseCannonSectorSettings(R"({"target_marker": {"end_gap": 10, "tick_count": 4}})", error);
    REQUIRE(marked);
    REQUIRE(marked->target_marker);
    REQUIRE(marked->target_marker->end_gap == 10.0f);
    REQUIRE(marked->target_marker->end_angle == 140.0f);
    REQUIRE_FALSE(ParseCannonSectorSettings(R"({"target_marker": {"end_angle": 400}})", error));
    REQUIRE(error.find("target_marker.end_angle") != std::string::npos);
    REQUIRE_FALSE(ParseCannonSectorSettings(R"({"target_marker": {"tick_count": 2.5}})", error));
    REQUIRE_FALSE(ParseCannonSectorSettings(R"({"target_marker": 1})", error));
}

TEST_CASE("the target arc spans the ship's scaled beam before its hull, bending more seen end-on")
{
    using namespace storm::sea_ai;
    TargetMarkerSettings m;
    const glm::vec2 own(0.0f, 0.0f), target(0.0f, 400.0f);
    // seen broadside-on (the target heads east, across the line of sight)
    const auto side = TargetArcFor(m, own, target, 1.5707963f, 10.0f, 50.0f);
    REQUIRE(side);
    const float size = 18.0f * m.width_scale * m.end_width; // a 10 m beam scales under the minimum size
    REQUIRE(glm::distance(side->At(-1.0f), side->At(1.0f)) == Approx(2.0f * size));
    // the chord stands half the beam and the end gap short of the target, the middle bulges to the own ship
    const glm::vec2 chord = (side->At(-1.0f) + side->At(1.0f)) * 0.5f;
    REQUIRE(chord.y == Approx(400.0f - 5.0f - m.end_gap));
    REQUIRE(side->At(0.0f).y < chord.y);
    REQUIRE(side->half == Approx(m.minimum_bend_angle * 0.5f * 0.017453292f));
    REQUIRE(side->sharp == 0.0f);

    // seen bow-on: the same chord bent by end_angle, before half the length
    const auto bow = TargetArcFor(m, own, target, 0.0f, 10.0f, 50.0f);
    REQUIRE(bow);
    REQUIRE(bow->half == Approx(m.end_angle * 0.5f * 0.017453292f));
    REQUIRE(glm::distance(bow->At(-1.0f), bow->At(1.0f)) == Approx(2.0f * size));
    REQUIRE((bow->At(-1.0f) + bow->At(1.0f)).y * 0.5f == Approx(400.0f - 25.0f - m.end_gap));
    REQUIRE(400.0f - 25.0f - m.end_gap - bow->At(0.0f).y > chord.y - side->At(0.0f).y);

    // within 100 m the gap closes and the strokes are of pixels
    const auto near = TargetArcFor(m, own, glm::vec2(0.0f, 80.0f), 1.5707963f, 10.0f, 50.0f);
    REQUIRE(near);
    REQUIRE((near->At(-1.0f) + near->At(1.0f)).y * 0.5f == Approx(75.0f));
    REQUIRE(near->sharp == 1.0f);
    REQUIRE_FALSE(TargetArcFor(m, own, own, 0.0f, 10.0f, 50.0f));
}

TEST_CASE("a ball's range is a number for a gun under the calm sea's plane too")
{
    constexpr float g = 9.81f;
    const auto level = storm::sea_ai::aim::FireRange(0.0f, 72.0f, 0.28f, g);
    CHECK(level == Approx(72.0f * 72.0f * std::sin(0.56f) / g));
    CHECK(storm::sea_ai::aim::FireRange(3.0f, 72.0f, 0.28f, g) > level);
    CHECK(storm::sea_ai::aim::FireRange(3.0f, 72.0f, -0.05f, g) > 0.0f);
    // a ship 5.5 m down in a trough and rolled: the ball does not rise to the plane, its range is the top of its arc
    const float trough = storm::sea_ai::aim::FireRange(1.9f - 5.5f, 72.4f, 0.28f - 0.168f, g);
    CHECK(trough == Approx(0.5f * storm::sea_ai::aim::FireRange(0.0f, 72.4f, 0.28f - 0.168f, g)));
    CHECK(storm::sea_ai::aim::FireRange(-3.6f, 72.4f, -0.1f, g) == 0.0f);
}

TEST_CASE("the aiming camera keeps within the aimed board's zone, through the bow")
{
    using namespace storm::sea_cameras;
    REQUIRE(LimitAy(1.0f, 0.5f, 2.5f) == 1.0f);
    REQUIRE(LimitAy(3.0f, 0.5f, 2.5f) == 2.5f);
    // a zone across the bow: 7/4 pi .. 1/4 pi; the gap goes to the nearer limit by the bow's half
    REQUIRE(LimitAy(0.1f, kDefaultMinAy, kDefaultMaxAy) == 0.1f);
    REQUIRE(LimitAy(1.0f, kDefaultMinAy, kDefaultMaxAy) == kDefaultMaxAy);
    REQUIRE(LimitAy(4.0f, kDefaultMinAy, kDefaultMaxAy) == kDefaultMinAy);
    // the elevation eases towards the aim beyond a dead zone, and does not move inside it
    REQUIRE(FollowPitch(0.0f, 0.01f, 1.0f, 0.016f) == 0.0f);
    REQUIRE(FollowPitch(0.0f, 0.3f, 1.0f, 0.016f) > 0.0f);
    REQUIRE(FollowPitch(0.0f, 0.3f, 1.0f, 100.0f) == Approx(0.3f - 0.06f));
}

TEST_CASE("the crosshair balls gather by the density and chase with their axes arriving together")
{
    using namespace storm::sea_ai::aim;
    const std::vector<glm::vec3> cannons{{2.0f, 1.0f, -6.0f}, {2.0f, 1.0f, 0.0f}, {2.0f, 1.0f, 6.0f}};
    const glm::vec3 ship(0.0f), target(100.0f, 2.0f, 0.0f);
    const float starboard = std::numbers::pi_v<float> / 2.0f;
    const auto tight = Pattern(cannons, target, ship, starboard, 1.0f, false);
    for (const auto &p : tight)
        REQUIRE(glm::length(p - target) == Approx(0.0f).margin(1e-4));
    // the bow cannon's ball goes ahead of the aim, at half the layout's spread; a lock halves it again
    const auto half = Pattern(cannons, target, ship, starboard, 0.5f, false);
    REQUIRE(half[2].z == Approx(3.0f));
    REQUIRE(Pattern(cannons, target, ship, starboard, 0.5f, true)[2].z == Approx(1.5f));

    const Polar moved = Chase({100.0f, 0.0f, 0.0f}, {140.0f, 0.1f, 1.0f}, 4.0f, 0.1f, 1.0f);
    REQUIRE(moved.distance == Approx(104.0f)); // the slowest axis at full speed: ten frames for all three
    REQUIRE(moved.ay == Approx(0.01f));
    REQUIRE(moved.height == Approx(0.1f));
    REQUIRE(SliderToDistance(DistanceToSlider(300.0f, 700.0f), 700.0f) == Approx(300.0f));
}

TEST_CASE("the aim takes the fort cannon nearest its line and distance, one it sees")
{
    using namespace storm::sea_ai::aim;
    // within 15 m across, 25 m along of the aim, beyond the nearest aim
    REQUIRE(FortCannonScore(300.0f, 0.0f, 300.0f) == Approx(0.0f));
    REQUIRE(FortCannonScore(310.0f, 6.0f, 300.0f) == Approx(36.0f / 225.0f + 100.0f / 625.0f));
    REQUIRE_FALSE(FortCannonScore(300.0f, 15.5f, 300.0f));
    REQUIRE_FALSE(FortCannonScore(330.0f, 0.0f, 300.0f));
    REQUIRE_FALSE(FortCannonScore(20.0f, 0.0f, 20.0f));
    // across weighs by 15 m, along by 25 m: 10 m across loses to 10 m along
    REQUIRE(*FortCannonScore(300.0f, 10.0f, 300.0f) > *FortCannonScore(310.0f, 0.0f, 300.0f));
    // a passed-over fort stays so while a cannon is ahead within 30 m across and 50 m of the distance
    REQUIRE(FortStaysPassedOver(340.0f, 30.0f, 300.0f));
    REQUIRE_FALSE(FortStaysPassedOver(360.0f, 0.0f, 300.0f));
    REQUIRE_FALSE(FortStaysPassedOver(-10.0f, 0.0f, 30.0f));
    // seen: the trace reaches within 1 % of the way, 2 m at most
    REQUIRE(TraceSees(2.0f, 400.0f));
    REQUIRE(TraceSees(0.996f, 400.0f));
    REQUIRE_FALSE(TraceSees(0.994f, 400.0f));
    REQUIRE(TraceSees(0.991f, 100.0f));
    REQUIRE_FALSE(TraceSees(0.5f, 100.0f));
}
