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
        StepHeel(state, moment, 1.0 / 60.0, body, settings.maximum_heel * 0.017453292519943295, 1.0);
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
