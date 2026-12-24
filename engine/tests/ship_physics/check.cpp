#include "ship_physics.hpp"

#include <cmath>

#include <catch2/catch.hpp>

using namespace storm::ship;

TEST_CASE("ship_physics_settings")
{
    std::string error;
    const auto read = ParseShipPhysics(R"({"maximum_heel": 12.5, "gusts": false, "stability": 0.2})", error);
    REQUIRE(read);
    CHECK((read->maximum_heel == 12.5f && !read->gusts && read->stability == 0.2f));
    // keys the file leaves out keep that engine's defaults
    CHECK((read->wind_heel && read->maximum_roll == 55.0f && read->wind_full_angle == 60.0f));

    CHECK_FALSE(ParseShipPhysics(R"({"maximum_roll": 80})", error));
    CHECK(error.find("maximum_roll") != std::string::npos);
    CHECK_FALSE(ParseShipPhysics(R"({"wind_dead_angle": 50, "wind_full_angle": 50.5})", error));
    CHECK_FALSE(ParseShipPhysics(R"({"inertia": "heavy"})", error));
    CHECK_FALSE(ParseShipPhysics("[1, 2]", error));
}

TEST_CASE("ship_physics_heel_settles_where_righting_meets_wind")
{
    ShipPhysicsSettings settings;
    const HeelBody body = HeelBodyFor(3000.0f, 12.0f, settings);
    HeelState state;
    const double moment = 0.1 * body.stiffness;
    for (int i = 0; i < 60 * 60; ++i)
        StepHeel(state, moment, 1.0 / 60.0, body, settings, 1.0);
    CHECK(std::abs(std::sin(state.angle) - 0.1) < 1e-4);
    CHECK(std::abs(state.velocity) < 1e-4);
}

TEST_CASE("ship_physics_tracking_reaches_a_still_target")
{
    TrackedValue tracked;
    ResetTracked(tracked, 0.0);
    for (int i = 0; i < 600; ++i)
        Track(tracked, 2.0, 1.0 / 60.0, 6.0, 20.0);
    CHECK(std::abs(tracked.value - 2.0) < 1e-3);
}

namespace
{
constexpr double kDegree = 0.017453292519943295;

// The heel of a hull after `seconds` under a third of the moment that keeps it at the maximum.
HeelState HeelAfter(double seconds, const ShipPhysicsSettings &settings)
{
    const HeelBody body = HeelBodyFor(3000.0f, 12.0f, settings);
    HeelState state;
    for (int i = 0; i < static_cast<int>(seconds * 60.0); ++i)
        StepHeel(state, body.stiffness * 0.05, 1.0 / 60.0, body, settings, 1.0);
    return state;
}
} // namespace

// The motion of a file without the later keys, in the numbers it had before they could be set.
TEST_CASE("ship_physics_without_the_later_keys_moves_as_before")
{
    std::string error;
    const auto settings = ParseShipPhysics(
        R"({"damping": 1.5, "inertia": 3, "maximum_heel": 10, "maximum_roll": 40, "sail_pressure": 1.5, "stability": 0.1})",
        error);
    REQUIRE(settings);
    const HeelBody body = HeelBodyFor(3000.0f, 12.0f, *settings);
    CHECK(body.inertia == Approx(3.0 * body.mass * 0.1444 * 144.0));
    CHECK(WaveRoll(std::tan(0.3), *settings) == Approx(0.3));
    CHECK(WaveRoll(2.0, *settings) == Approx(0.45));
    CHECK(WaveRoll(-2.0, *settings) == Approx(-0.45));
    CHECK(TurnRoll(0.1, *settings) == Approx(0.1));
    CHECK(TurnRoll(1.0, *settings) == Approx(0.25));
    const HeelState heel = HeelAfter(2.0, *settings);
    CHECK(heel.angle == Approx(0.00741999066129).epsilon(1e-5));
    CHECK(heel.velocity == Approx(0.00587203925511).epsilon(1e-5));
}

TEST_CASE("ship_physics_reads_the_later_keys")
{
    std::string error;
    const auto settings = ParseShipPhysics(R"({
        "air_density": 1.225, "gyration_radius": 0.38, "maximum_heel": 8.5, "maximum_roll": 30, "maximum_turn_roll": 8.5,
        "maximum_wave_roll": 24.6, "moment_smoothing": 0.25, "pivot_depth": 0.5, "quadratic_damping": 0.4,
        "turn_roll_scale": 0.5, "wave_roll_scale": 1, "wind_dead_angle": 20, "wind_full_angle": 60})",
                                           error);
    INFO(error);
    REQUIRE(settings);
    CHECK(settings->maximum_roll == 30.0f);
    CHECK(TurnRoll(0.1, *settings) == Approx(0.05));
    CHECK(TurnRoll(1.0, *settings) == Approx(8.5 * kDegree));
    CHECK(WaveRoll(2.0, *settings) == Approx(24.6 * kDegree));
}

TEST_CASE("ship_physics_later_keys_change_the_motion")
{
    const ShipPhysicsSettings base;
    ShipPhysicsSettings wide = base, slow = base, thick = base, at_once = base, half = base;
    wide.gyration_radius = 0.76f;
    CHECK(HeelBodyFor(3000.0f, 12.0f, wide).inertia == Approx(4.0 * HeelBodyFor(3000.0f, 12.0f, base).inertia));
    slow.moment_smoothing = 2.0f;
    at_once.moment_smoothing = 0.0f;
    CHECK(HeelAfter(0.5, slow).angle < HeelAfter(0.5, base).angle);
    CHECK(HeelAfter(0.5, at_once).angle > HeelAfter(0.5, base).angle);
    thick.quadratic_damping = 5.0f;
    CHECK(HeelAfter(1.0, thick).angle < HeelAfter(1.0, base).angle);
    half.wave_roll_scale = 0.5f;
    CHECK(WaveRoll(std::tan(0.3), half) == Approx(0.15));
}
