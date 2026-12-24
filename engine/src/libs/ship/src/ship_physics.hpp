// The ship motion of Caribbean Legend: the hull rides a plane fitted to the water
// under it through springs, and the wind heels it through the sails' moment against the hull's righting moment. A game
// turns it on by shipping resource/INI/ShipPhysics.json; without the file a ship moves as in the older games.
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace storm::ship
{
// The file's settings with that engine's defaults for a key it leaves out.
struct ShipPhysicsSettings
{
    bool wind_heel = true;
    bool gusts = true;
    float wind_scale = 1.0f;
    float sail_pressure = 1.2f;
    float mass_scale = 1.0f;
    float stability = 0.08f;
    float inertia = 1.3f;
    float damping = 0.65f;
    float maximum_heel = 30.0f; // degrees
    float maximum_roll = 55.0f; // degrees
    float wind_dead_angle = 20.0f;
    float wind_full_angle = 60.0f;
    float heave_response = 6.0f;
    float angular_response = 5.0f;
    float heave_acceleration = 20.0f;
    float angular_acceleration = 1.0f;
    float air_density = 1.225f;              // kg/m^3
    float gyration_radius = 0.38f;           // of the roll, in beams
    float quadratic_damping = 0.4f;          // of the roll speed's square, 1/rad
    float moment_smoothing = 0.25f;          // s in which the sails' moment reaches the hull; 0 at once
    float pivot_depth = 0.5f;                // of the roll axis below the waterline, in drafts
    float wave_roll_scale = 1.0f;            // the roll of the water plane taken by the hull
    float maximum_wave_roll = 25.783100781f; // degrees (0.45 rad)
    float turn_roll_scale = 1.0f;            // lean per radian a second of turn
    float maximum_turn_roll = 14.323944878f; // degrees (0.25 rad)
};

// Reads the file's text. A value outside the range that engine accepts, a full wind angle not a degree past the dead
// one or text that is not an object is an error: `error` names it and nothing is returned.
std::optional<ShipPhysicsSettings> ParseShipPhysics(std::string_view text, std::string &error);

// A value following a moving target as a critically damped spring of rate `omega` (1/s) whose speed and change of
// speed are held under `max_acceleration`, stepped at 120 Hz.
struct TrackedValue
{
    double value = 0.0, velocity = 0.0, target = 0.0, acceleration = 0.0;
};
void ResetTracked(TrackedValue &tracked, double value);
void Track(TrackedValue &tracked, double target, double dt, double omega, double max_acceleration);

// The water plane under the hull: height at the centre and its slopes along the hull's x (beam) and z (length).
struct WaterPlane
{
    double height = 0.0, slope_x = 0.0, slope_z = 0.0;
    bool valid = false;
};
// The 6 x 6 water heights sampled over the hull box, [ix][iz] at x = (ix * 0.2 - 0.5) * beam,
// z = (iz * 0.2 - 0.5) * length, fitted by least squares.
WaterPlane FitWaterPlane(const std::array<std::array<float, 6>, 6> &heights, float beam, float length);

// The hull against the wind: mass from the ship's weight in hundredweight, metacentric height and roll inertia from
// its beam, the righting stiffness and the damping they give.
struct HeelBody
{
    double mass = 0.0, metacentric_height = 0.0, inertia = 0.0, stiffness = 0.0, damping = 0.0;
};
HeelBody HeelBodyFor(float weight_cwt, float beam, const ShipPhysicsSettings &settings);

struct HeelState
{
    double angle = 0.0, velocity = 0.0, acceleration = 0.0, moment = 0.0;
};
// Steps the heel under the sails' `moment` (N m about the hull's forward axis), held to what keeps the hull under the
// maximum heel and scaled by the wind course `factor`.
void StepHeel(HeelState &state, double moment, double dt, const HeelBody &body, const ShipPhysicsSettings &settings,
              double factor);

// The roll the hull takes from a water plane of this slope along the beam, and its lean into a turn of this speed
// (rad/s); radians.
double WaveRoll(double slope, const ShipPhysicsSettings &settings);
double TurnRoll(double turn_speed, const ShipPhysicsSettings &settings);

// How much of the heeling moment a wind at this angle to the hull's forward axis gives (degrees folded to 0..90):
// none inside the dead angle, all past the full angle, smooth between.
double WindCourseFactor(double angle_degrees, const ShipPhysicsSettings &settings);
} // namespace storm::ship
