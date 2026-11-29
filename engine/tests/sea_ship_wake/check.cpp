// The sea's ship wake emitters (src/libs/sea/src/ship_wake.cpp): the speeds in knots, the arms' shapes at the ends of
// their speed range, the bounds the GPU pass culls by, the square around the player and the nearest-first limit.
#include "ship_wake.hpp"

#include <catch2/catch.hpp>

#include <cmath>
#include <numbers>

using namespace storm;
using Catch::Matchers::WithinAbs;

namespace
{
scene_data::FftWakeArm Arm(float slow_angle, float fast_angle)
{
    scene_data::FftWakeArm arm;
    arm.enabled = true;
    arm.minimum_speed = 1.0f;
    arm.slow_speed = 6.0f;
    arm.fast_speed = 12.0f;
    arm.thickness = 2.0f;
    arm.slow = {0.5f, 2.0f, 10.0f, slow_angle, 2.0f, 0.0f, 1.5f, 0.0f, 0.2f};
    arm.fast = {0.4f, 1.0f, 20.0f, fast_angle, 1.0f, 0.5f, 2.0f, 0.0f, 0.6f};
    return arm;
}

scene_data::FftShipWake Wake()
{
    scene_data::FftShipWake wake;
    wake.bow = Arm(40.0f, 30.0f);
    wake.stern = Arm(30.0f, 15.0f);
    wake.keel = Arm(3.0f, 10.0f);
    wake.minimum_world_size = 128.0f;
    wake.wave_height = 1.5f;
    wake.bow_foam_width = wake.stern_foam_width = 0.8f;
    return wake;
}

float Knots(float knots)
{
    return knots / 1.9438446f; // m/s
}

bool Inside(const glm::vec4 &bounds, glm::vec2 p)
{
    return p.x >= bounds.x && p.y >= bounds.y && p.x <= bounds.z && p.y <= bounds.w;
}
} // namespace

TEST_CASE("ship wake emitters follow the hull's speed in knots")
{
    const auto wake = Wake();
    sea::ShipWakeHull hull{{100.0, -50.0}, {0.0f, 1.0f}, 30.0f, 8.0f, Knots(0.5f)};
    // Under the arms' minimum speed nothing rises.
    auto e = sea::BuildShipWakeEmitter(wake, hull, {100.0, -50.0});
    CHECK((e.bow.x == 0.0f && e.stern.x == 0.0f && e.keel.x == 0.0f));
    // Past the fast speed: the fast shape, its width times the thickness over two, its angle's slope, the bow arm's
    // whole length its hull share plus its own.
    hull.speed = Knots(14.0f);
    e = sea::BuildShipWakeEmitter(wake, hull, {100.0, -50.0});
    CHECK_THAT(e.bow.x, WithinAbs(0.4f, 1e-5f));
    CHECK_THAT(e.bow.y, WithinAbs(1.0f, 1e-5f));
    CHECK_THAT(e.stern.w, WithinAbs(std::tan(15.0f * std::numbers::pi_v<float> / 180.0f), 1e-5f));
    CHECK_THAT(e.geometry.x, WithinAbs(30.0f * 0.6f + 20.0f, 1e-4f));
    CHECK_THAT(e.hull.w, WithinAbs(0.5f, 1e-6f)); // past the bend's speeds (none): the fast shape's hull follow
    // At the slow speed exactly: the slow shape at full height.
    hull.speed = Knots(6.0f);
    e = sea::BuildShipWakeEmitter(wake, hull, {100.0, -50.0});
    CHECK_THAT(e.bow.x, WithinAbs(0.5f, 1e-4f));
    CHECK_THAT(e.bow.z, WithinAbs(10.0f, 1e-4f));
}

TEST_CASE("ship wake bounds hold the hull and its arms' ends")
{
    const auto wake = Wake();
    const glm::vec2 heading = glm::normalize(glm::vec2(1.0f, 1.0f));
    const sea::ShipWakeHull hull{{10.0, 20.0}, heading, 30.0f, 8.0f, Knots(14.0f)};
    const auto e = sea::BuildShipWakeEmitter(wake, hull, {0.0, 0.0});
    const glm::vec2 middle(10.0f, 20.0f), side(-heading.y, heading.x);
    CHECK(Inside(e.bounds, middle + heading * 15.0f));           // the stem
    CHECK(Inside(e.bounds, middle - heading * (15.0f + 20.0f))); // the stern arms' ends
    const float arm = e.geometry.x * e.bow.w;                    // the bow arm's spread at its end
    CHECK(Inside(e.bounds, middle + heading * (15.0f - e.geometry.x) + side * arm));
    CHECK(Inside(e.bounds, middle + heading * (15.0f - e.geometry.x) - side * arm));
}

TEST_CASE("ship wake square and the nearest hulls")
{
    const auto wake = Wake();
    const sea::ShipWakeHull player{{0.0, 0.0}, {0.0f, 1.0f}, 30.0f, 8.0f, Knots(14.0f)};
    const auto square = sea::ShipWakeSquareOf(wake, &player, {500.0, 500.0});
    CHECK(square.size >= 128.0f);
    CHECK(std::abs(square.centre.x) < 1.0);
    CHECK(square.centre.y < 0.0); // the wake lies astern: the square's centre is behind the hull's middle
    CHECK(sea::ShipWakeSquareOf(wake, nullptr, {500.0, 500.0}).centre == glm::dvec2(500.0, 500.0));

    std::vector<sea::ShipWakeHull> hulls;
    for (int i = 0; i < 20; ++i)
        hulls.push_back({{0.0, 3.0 * i}, {0.0f, 1.0f}, 30.0f, 8.0f, Knots(14.0f)});
    hulls.push_back({{2000.0, 0.0}, {0.0f, 1.0f}, 30.0f, 8.0f, Knots(14.0f)}); // far outside the square
    hulls.push_back({{5.0, 0.0}, {0.0f, 1.0f}, 30.0f, 8.0f, 0.0f});            // at rest
    std::vector<render::EffectsShipWakeEmitter> out;
    CHECK(sea::ShipWakeEmitters(wake, hulls, square, 16, out) == 20);
    REQUIRE(out.size() == 16);
    for (size_t i = 1; i < out.size(); ++i)
        CHECK(glm::length(glm::vec2(out[i].pose)) >= glm::length(glm::vec2(out[i - 1].pose)));
}
