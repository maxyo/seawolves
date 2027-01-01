// The sea's ship wake emitters (src/libs/sea/src/ship_wake.cpp): the speeds in knots, the arms' shapes at the ends of
// their speed range, the bounds the GPU pass culls by, the square around the player and the nearest-first limit; the
// ships' foam patches (ship_foam_patches.cpp): laid by distance, none too slow, dying at their lifetime, the budget;
// the waterline they hang on (ship/src/waterline_follow.hpp).
#include "ship_foam_patches.hpp"
#include "ship_wake.hpp"
#include "waterline_follow.hpp"

#include <catch2/catch.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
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

namespace
{
scene_data::FftShipFoamPatches FoamPatches()
{
    scene_data::FftShipFoamPatches s;
    s.strength = 2.0f;
    s.bow_strength = 1.0f;
    s.bow_width = 3.7f;
    s.bow_trail_position = 0.11f;
    s.minimum_speed = 0.8f;
    s.full_speed = 18.0f;
    s.slow_length = 13.0f;
    s.fast_length = 60.0f;
    s.lifetime = 36.8f;
    s.stern_strength = 0.2f;
    s.stern_width = 1.0f;
    s.stern_offset = -7.9f;
    s.spread = 0.535f;
    s.decay = 0.5f;
    s.core_strength = 1.05f;
    s.edge_strength = 1.2f;
    s.eddy_size = 13.0f;
    s.breakup = 1.0f;
    s.animation_speed = 2.0f;
    s.animation_duration = 6.0f;
    s.emission_rate = 1.65f;
    s.drift = 0.5f;
    s.flow_drag = 1.25f;
    s.bow_spread = 0.015f;
    s.stretch = 1.05f;
    s.near_distance = 150.0f;
    s.far_distance = 600.0f;
    s.maximum_patches = 256;
    s.maximum_ships = 8;
    return s;
}

// A hull of 40 x 10 m sailing along +z at `speed` m/s for `seconds`, 60 frames a second.
sea::ShipFoamHull FoamHull(uint64_t id, double x, double z, float speed)
{
    sea::ShipFoamHull h;
    h.identity = id;
    h.middle = {x, z};
    h.length = 40.0f;
    h.beam = 10.0f;
    h.speed = speed;
    h.half_beam.fill(4.0f);
    return h;
}

void Sail(sea::ShipFoamPatches &patches, const scene_data::FftShipFoamPatches &s, std::vector<sea::ShipFoamHull> hulls,
          float seconds)
{
    constexpr float dt = 1.0f / 60.0f;
    for (int frame = 0; frame < static_cast<int>(seconds / dt); ++frame)
    {
        patches.Update(s, hulls, {0.0, 30.0, hulls.front().middle.y}, dt);
        for (sea::ShipFoamHull &h : hulls)
            h.middle.y += h.speed * dt;
    }
}
} // namespace

TEST_CASE("ship foam patches are laid by the distance a hull travels, none below the minimum speed")
{
    const scene_data::FftShipFoamPatches s = FoamPatches();
    sea::ShipFoamPatches still;
    Sail(still, s, {FoamHull(1, 0.0, 0.0, 0.3f)}, 4.0f); // 0.58 knots, under the minimum
    CHECK(still.Count() == 0);
    CHECK(still.Ships() == 1);

    // 6 m/s for 5 s = 30 m: the three sources lay a patch every 2.2 m or so each (0.28 / 1.65 x 13 m), at least
    // three a source; within the budget.
    sea::ShipFoamPatches sailing;
    Sail(sailing, s, {FoamHull(1, 0.0, 0.0, 6.0f)}, 5.0f);
    CHECK(sailing.Count() >= 3 * 9);
    CHECK(sailing.Count() <= sea::ShipFoamPatches::kMaxPerShip);
    std::vector<render::EffectsShipFoamPatch> drawn;
    sailing.Patches(s, {0.0, 0.0}, {0.0, 30.0, 30.0}, drawn);
    REQUIRE(!drawn.empty());
    for (const auto &p : drawn)
    {
        CHECK(p.place.y <= 47.0f); // behind the bow's station (16.5 m ahead of the middle, now at z = 30)
        CHECK_THAT(p.place.z * p.place.z + p.place.w * p.place.w, WithinAbs(1.0, 1e-4));
        CHECK((p.shape.x > 0.0f && p.shape.y > 0.0f && p.shape.z > 0.0f && p.shape.w >= 0.0f && p.shape.w < 1.0f));
    }
    // the same hull the same way: the same patches (seeded by the hull, not by chance)
    sea::ShipFoamPatches again;
    Sail(again, s, {FoamHull(1, 0.0, 0.0, 6.0f)}, 5.0f);
    std::vector<render::EffectsShipFoamPatch> drawn_again;
    again.Patches(s, {0.0, 0.0}, {0.0, 30.0, 30.0}, drawn_again);
    REQUIRE(drawn_again.size() == drawn.size());
    CHECK(drawn_again.front().place == drawn.front().place);
}

TEST_CASE("ship foam patches die at their lifetime and a moved hull starts its trail again")
{
    scene_data::FftShipFoamPatches s = FoamPatches();
    s.lifetime = 2.0f;
    sea::ShipFoamPatches patches;
    std::vector<sea::ShipFoamHull> hull{FoamHull(1, 0.0, 0.0, 6.0f)};
    Sail(patches, s, hull, 1.0f);
    REQUIRE(patches.Count() > 0);
    hull.front().middle.y = 6.0;
    hull.front().speed = 0.0f; // stops: lays no more
    for (int frame = 0; frame < 2 * 60 + 2; ++frame)
        patches.Update(s, hull, {0.0, 30.0, 0.0}, 1.0f / 60.0f);
    CHECK(patches.Count() == 0);

    Sail(patches, s, {FoamHull(1, 0.0, 6.0, 6.0f)}, 1.0f);
    REQUIRE(patches.Count() > 0);
    hull.front().middle.y = 500.0; // a jump: the old trail is dropped
    patches.Update(s, hull, {0.0, 30.0, 500.0}, 1.0f / 60.0f);
    CHECK(patches.Count() == 0);
}

TEST_CASE("ship foam patches are the same whatever the length of the frames")
{
    // 13 knots for 40 s in even short frames, in long ones (time sped up eight times) and in a mix of both, the hull
    // placed by the motion of the frame before, as the ship draws it.
    const scene_data::FftShipFoamPatches s = FoamPatches();
    constexpr float kSpeed = 6.7f, kSeconds = 40.0f;
    const auto sail = [&](const std::vector<float> &frames) {
        sea::ShipFoamPatches patches;
        std::vector<sea::ShipFoamHull> hull{FoamHull(1, 0.0, 0.0, kSpeed)};
        float time = 0.0f;
        for (size_t i = 0; time < kSeconds; ++i)
        {
            const float dt = frames[i % frames.size()];
            patches.Update(s, hull, {0.0, 30.0, hull.front().middle.y}, dt);
            hull.front().middle.y += kSpeed * dt;
            time += dt;
        }
        std::vector<render::EffectsShipFoamPatch> drawn;
        patches.Patches(s, hull.front().middle, {0.0, 30.0, hull.front().middle.y}, drawn);
        float age = 0.0f, end = 0.0f;
        for (const auto &p : drawn)
            age = std::max(age, p.state.y), end = std::min(end, p.place.y);
        return std::array<float, 3>{static_cast<float>(drawn.size()), age, end};
    };
    const auto even = sail({1.0f / 60.0f});
    REQUIRE(even[0] > 30.0f);
    for (const auto &frames : {std::vector<float>{0.68f}, {0.8f, 0.016f}, {0.128f, 0.264f, 0.56f, 0.68f}})
    {
        const auto other = sail(frames);
        CHECK_THAT(other[0], WithinAbs(even[0], 0.1f * even[0]));
        CHECK_THAT(other[1], WithinAbs(even[1], 1.0f));          // seconds of the oldest
        CHECK_THAT(other[2], WithinAbs(even[2], 1.5f * kSpeed)); // where the trail ends astern
    }
}

TEST_CASE("ship foam patches: the nearest ships share the budget, the farthest have none")
{
    scene_data::FftShipFoamPatches s = FoamPatches();
    s.maximum_ships = 2;
    s.maximum_patches = 30;
    sea::ShipFoamPatches patches;
    std::vector<sea::ShipFoamHull> hulls{FoamHull(1, 0.0, 0.0, 9.0f), FoamHull(2, 50.0, 0.0, 9.0f),
                                         FoamHull(3, 100.0, 0.0, 9.0f), FoamHull(4, 2000.0, 0.0, 9.0f)};
    hulls[2].player = true; // the player's first, whatever the distance
    Sail(patches, s, hulls, 10.0f);
    CHECK(patches.Ships() == 2);
    CHECK(patches.Count() <= 30);
    CHECK(patches.Count() >= 28); // 15 each, kept full while sailing
    std::vector<render::EffectsShipFoamPatch> drawn;
    patches.Patches(s, {0.0, 0.0}, {50.0, 30.0, 90.0}, drawn);
    const auto at = [&](float from, float to) {
        return std::count_if(drawn.begin(), drawn.end(),
                             [&](const auto &p) { return p.place.x > from && p.place.x < to; });
    };
    CHECK(at(80.0f, 120.0f) > 0); // the player's
    CHECK(at(-20.0f, 20.0f) > 0); // the nearest other
    CHECK(at(30.0f, 70.0f) == 0);
}

TEST_CASE("the reported waterline follows the solved one without its steps")
{
    // Solved every sixth frame at 60 frames a second, the stem going from one section of the scan to the next.
    constexpr float kFrame = 1.0f / 60.0f, kStep = 0.75f;
    render::EffectsWaveSource solved, reported;
    solved.stem = reported.stem = 15.0f;
    float largest = 0.0f;
    for (int frame = 0; frame < 600; ++frame)
    {
        solved.stem = 15.0f + ((frame / 6) % 2 ? kStep : 0.0f);
        const float before = reported.stem;
        ship::FollowWaterline(reported, solved, kFrame);
        largest = std::max(largest, std::abs(reported.stem - before));
    }
    CHECK(largest < 0.06f * kStep);
    // A waterline that stays is reached, all of it; the first one is taken at once.
    solved = {.half_length = 14.0f, .half_width = 4.0f, .stern = -13.0f, .stem = 15.0f};
    solved.station_side.fill(0.2f);
    solved.station_half.fill(3.0f);
    const auto same = [&](float within) {
        return std::abs(reported.stem - solved.stem) <= within && std::abs(reported.stern - solved.stern) <= within &&
               std::abs(reported.half_length - solved.half_length) <= within &&
               std::abs(reported.half_width - solved.half_width) <= within &&
               std::abs(reported.station_side[7] - solved.station_side[7]) <= within &&
               std::abs(reported.station_half[7] - solved.station_half[7]) <= within;
    };
    for (int frame = 0; frame < 180; ++frame)
        ship::FollowWaterline(reported, solved, kFrame);
    CHECK(same(0.01f));
    reported = {};
    ship::FollowWaterline(reported, solved, std::numeric_limits<float>::infinity());
    CHECK(same(0.0001f));
}
