// The cannon range overlay's shades, the aiming camera's limits and the broadside aim's crosshair.
#include "cannons_range.hpp"
#include "cannon_aim.hpp"
#include "fire_camera_view.hpp"

#include <catch2/catch.hpp>

using storm::sea_ai::CannonsRange;

TEST_CASE("a charged board keeps its colours, a reloading one blinks")
{
    const CannonsRange range{0x00FFFFFF, 0x19FFFFFF, 0x00FF0000, 0x4BFF0000, 2.0f, 1.0f, true};
    const auto charged = range.BoardShades(true, 0.7f);
    REQUIRE((charged.nearColor == 0x00FFFFFF && charged.edgeColor == 0x19FFFFFF));

    const auto alpha = [&](float seconds) { return range.BoardShades(false, seconds).edgeColor >> 24; };
    REQUIRE(alpha(0.0f) == 0);         // the rise begins
    REQUIRE(alpha(1.0f) == 38);        // half way up: 75 / 2, rounded
    REQUIRE(alpha(1.999f) == 75);      // the top
    REQUIRE(alpha(2.5f) == 38);        // half way down
    REQUIRE(alpha(3.0f + 1.0f) == 38); // the next period
    REQUIRE((range.BoardShades(false, 1.0f).edgeColor & 0xFFFFFF) == 0xFF0000);
    REQUIRE(range.BoardShades(false, 1.0f).nearColor == 0x00FF0000); // no alpha to blink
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
