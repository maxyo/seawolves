#include "ship_physics.hpp"

#include <algorithm>
#include <cmath>

#include <fmt/format.h>
#include <nlohmann/json.hpp>

namespace storm::ship
{
namespace
{
constexpr double kDegree = 0.017453292519943295;

struct Range
{
    const char *name;
    float ShipPhysicsSettings::*field;
    float min, max;
};

// The accepted ranges of that engine's settings table.
constexpr Range kRanges[] = {
    {"wind_scale", &ShipPhysicsSettings::wind_scale, 0.1f, 3.0f},
    {"sail_pressure", &ShipPhysicsSettings::sail_pressure, 0.0f, 3.0f},
    {"mass_scale", &ShipPhysicsSettings::mass_scale, 0.25f, 4.0f},
    {"stability", &ShipPhysicsSettings::stability, 0.02f, 0.25f},
    {"inertia", &ShipPhysicsSettings::inertia, 0.5f, 4.0f},
    {"damping", &ShipPhysicsSettings::damping, 0.1f, 2.0f},
    {"maximum_heel", &ShipPhysicsSettings::maximum_heel, 1.0f, 45.0f},
    {"maximum_roll", &ShipPhysicsSettings::maximum_roll, 0.0f, 75.0f},
    {"wind_dead_angle", &ShipPhysicsSettings::wind_dead_angle, 0.0f, 60.0f},
    {"wind_full_angle", &ShipPhysicsSettings::wind_full_angle, 1.0f, 90.0f},
    {"heave_response", &ShipPhysicsSettings::heave_response, 1.0f, 15.0f},
    {"angular_response", &ShipPhysicsSettings::angular_response, 1.0f, 15.0f},
    {"heave_acceleration", &ShipPhysicsSettings::heave_acceleration, 2.0f, 50.0f},
    {"angular_acceleration", &ShipPhysicsSettings::angular_acceleration, 0.1f, 5.0f},
    {"air_density", &ShipPhysicsSettings::air_density, 0.5f, 2.0f},
    {"gyration_radius", &ShipPhysicsSettings::gyration_radius, 0.2f, 0.6f},
    {"quadratic_damping", &ShipPhysicsSettings::quadratic_damping, 0.0f, 3.0f},
    {"moment_smoothing", &ShipPhysicsSettings::moment_smoothing, 0.0f, 3.0f},
    {"pivot_depth", &ShipPhysicsSettings::pivot_depth, 0.0f, 1.0f},
    {"wave_roll_scale", &ShipPhysicsSettings::wave_roll_scale, 0.0f, 3.0f},
    {"maximum_wave_roll", &ShipPhysicsSettings::maximum_wave_roll, 0.0f, 60.0f},
    {"turn_roll_scale", &ShipPhysicsSettings::turn_roll_scale, 0.0f, 3.0f},
    {"maximum_turn_roll", &ShipPhysicsSettings::maximum_turn_roll, 0.0f, 45.0f},
};

int StepsFor(double dt)
{
    return std::max(1, static_cast<int>(std::ceil(dt * 120.0)));
}
} // namespace

std::optional<ShipPhysicsSettings> ParseShipPhysics(std::string_view text, std::string &error)
{
    const auto json = nlohmann::json::parse(text, nullptr, false);
    if (!json.is_object())
    {
        error = "the settings must be an object";
        return std::nullopt;
    }
    ShipPhysicsSettings settings;
    try
    {
        settings.wind_heel = json.value("wind_heel", settings.wind_heel);
        settings.gusts = json.value("gusts", settings.gusts);
        for (const Range &range : kRanges)
        {
            const float value = json.value(range.name, settings.*range.field);
            if (!std::isfinite(value) || value < range.min || value > range.max)
            {
                error = fmt::format("{} = {} is outside {}..{}", range.name, value, range.min, range.max);
                return std::nullopt;
            }
            settings.*range.field = value;
        }
    }
    catch (const nlohmann::json::exception &e)
    {
        error = e.what();
        return std::nullopt;
    }
    if (settings.wind_full_angle < settings.wind_dead_angle + 1.0f)
    {
        error = "wind_full_angle must exceed wind_dead_angle by at least one degree";
        return std::nullopt;
    }
    return settings;
}

void ResetTracked(TrackedValue &tracked, double value)
{
    if (!std::isfinite(value))
        value = 0.0;
    tracked = {value, 0.0, value, 0.0};
}

void Track(TrackedValue &tracked, double target, double dt, double omega, double max_acceleration)
{
    if (!std::isfinite(target) || !std::isfinite(dt) || dt <= 0.0)
        return;
    if (!std::isfinite(omega) || omega <= 0.0)
    {
        tracked.target = target;
        tracked.velocity = 0.0;
        tracked.acceleration = 0.0;
        return;
    }
    dt = std::min(dt, 10.0);
    omega = std::min(omega, 30.0);
    const int steps = StepsFor(dt);
    const double h = dt / steps;
    // The target moves linearly from the last one over the frame; the spring follows it and the acceleration limit
    // keeps the value able to stop at it.
    const double target_velocity = (target - tracked.target) / dt;
    const double decay = std::exp(-omega * h);
    const double lead = 2.0 * target_velocity / omega;
    const double accel = std::max(max_acceleration, 0.0);
    const double accel_step = accel * h;
    double x = tracked.value, v = tracked.velocity, previous_v = v;
    for (int i = 0; i < steps; ++i)
    {
        const double goal = tracked.target + i * h * target_velocity;
        const double next_goal = goal + target_velocity * h;
        const double j0 = (x - goal) + lead;
        const double j1 = j0 * omega + (v - target_velocity);
        double next_x = (j1 * h + j0) * decay + (next_goal - lead);
        double next_v = ((v - target_velocity) - j1 * omega * h) * decay + target_velocity;
        const double stop = std::sqrt(std::abs(next_goal - x) * 2.0 * accel + accel_step * accel_step);
        const double held = std::clamp(next_v, accel_step - stop, stop - accel_step);
        if (held != next_v || std::abs(next_v - v) > accel_step)
        {
            next_v = v + std::clamp(held - v, -accel_step, accel_step);
            next_x = (v + next_v) * h * 0.5 + x;
        }
        previous_v = v;
        x = next_x;
        v = next_v;
    }
    tracked.value = x;
    tracked.velocity = v;
    tracked.acceleration = (v - previous_v) / h;
    tracked.target = target;
}

WaterPlane FitWaterPlane(const std::array<std::array<float, 6>, 6> &heights, float beam, float length)
{
    double sum_x = 0.0, sum_z = 0.0, sum_h = 0.0;
    int count = 0;
    for (int ix = 0; ix < 6; ++ix)
        for (int iz = 0; iz < 6; ++iz)
            if (std::isfinite(heights[ix][iz]))
            {
                sum_x += (ix * 0.2 - 0.5) * beam;
                sum_z += (iz * 0.2 - 0.5) * length;
                sum_h += heights[ix][iz];
                ++count;
            }
    WaterPlane plane;
    if (count < 27)
        return plane;
    const double mx = sum_x / count, mz = sum_z / count, mh = sum_h / count;
    double xx = 0.0, zz = 0.0, xz = 0.0, xh = 0.0, zh = 0.0;
    for (int ix = 0; ix < 6; ++ix)
        for (int iz = 0; iz < 6; ++iz)
            if (std::isfinite(heights[ix][iz]))
            {
                const double x = (ix * 0.2 - 0.5) * beam - mx, z = (iz * 0.2 - 0.5) * length - mz;
                const double h = heights[ix][iz] - mh;
                xx += x * x;
                zz += z * z;
                xz += x * z;
                xh += x * h;
                zh += z * h;
            }
    const double det = xx * zz - xz * xz;
    if (det <= std::max(xx * zz, 1.0) * 1e-8)
        return plane;
    plane.slope_x = (xh * zz - zh * xz) / det;
    plane.slope_z = (zh * xx - xh * xz) / det;
    plane.height = mh - plane.slope_x * mx - plane.slope_z * mz;
    plane.valid = std::isfinite(plane.height) && std::isfinite(plane.slope_x) && std::isfinite(plane.slope_z);
    return plane;
}

HeelBody HeelBodyFor(float weight_cwt, float beam, const ShipPhysicsSettings &settings)
{
    const double b = std::max(static_cast<double>(beam), 1.0);
    HeelBody body;
    body.mass = std::max((weight_cwt - 99.0) * 50.800101600203206, 1000.0) * settings.mass_scale;
    body.metacentric_height = std::max(settings.stability * b, 0.1);
    body.inertia = settings.inertia * body.mass * settings.gyration_radius * settings.gyration_radius * b * b;
    body.stiffness = body.mass * 9.81 * body.metacentric_height;
    body.damping = std::sqrt(body.stiffness * body.inertia) * 2.0 * settings.damping;
    return body;
}

double WaveRoll(double slope, const ShipPhysicsSettings &settings)
{
    const double limit = settings.maximum_wave_roll * kDegree;
    return std::clamp(std::atan(slope) * settings.wave_roll_scale, -limit, limit);
}

double TurnRoll(double turn_speed, const ShipPhysicsSettings &settings)
{
    const double limit = settings.maximum_turn_roll * kDegree;
    return std::clamp(turn_speed * settings.turn_roll_scale, -limit, limit);
}

void StepHeel(HeelState &state, double moment, double dt, const HeelBody &body, const ShipPhysicsSettings &settings,
              double factor)
{
    if (!std::isfinite(moment) || !std::isfinite(dt) || dt <= 0.0 || body.inertia <= 0.0 || body.stiffness <= 0.0)
        return;
    const double max_heel = std::clamp(settings.maximum_heel * kDegree, kDegree, 60.0 * kDegree);
    const double limit = std::sin(max_heel) * body.stiffness;
    const double applied = std::clamp(moment, -limit, limit) * std::clamp(factor, 0.0, 1.0);
    dt = std::min(dt, 10.0);
    const int steps = StepsFor(dt);
    const double h = dt / steps;
    const double follow = settings.moment_smoothing > 0.0f ? -std::expm1(-h / settings.moment_smoothing) : 1.0;
    const auto accel = [&](double angle, double velocity) {
        return (state.moment - std::sin(angle) * body.stiffness - velocity * body.damping) / body.inertia -
               std::abs(velocity) * velocity * settings.quadratic_damping;
    };
    for (int i = 0; i < steps; ++i)
    {
        state.moment += follow * (applied - state.moment);
        const double a0 = state.angle, w0 = state.velocity;
        const double k1 = accel(a0, w0);
        const double w2 = w0 + k1 * h * 0.5;
        const double k2 = accel(a0 + w0 * h * 0.5, w2);
        const double w3 = w0 + k2 * h * 0.5;
        const double k3 = accel(a0 + w2 * h * 0.5, w3);
        const double w4 = w0 + k3 * h;
        const double k4 = accel(a0 + w3 * h, w4);
        state.angle = a0 + (w0 + 2.0 * w2 + 2.0 * w3 + w4) * h / 6.0;
        state.velocity = w0 + (k1 + 2.0 * k2 + 2.0 * k3 + k4) * h / 6.0;
        if (std::abs(state.angle) > max_heel)
        {
            state.angle = std::clamp(state.angle, -max_heel, max_heel);
            if (state.angle * state.velocity > 0.0)
                state.velocity = 0.0;
        }
        state.acceleration = (state.velocity - w0) / h;
    }
}

double WindCourseFactor(double angle_degrees, const ShipPhysicsSettings &settings)
{
    const double span = std::max(static_cast<double>(settings.wind_full_angle - settings.wind_dead_angle), 1.0);
    const double t = std::clamp((angle_degrees - settings.wind_dead_angle) / span, 0.0, 1.0);
    return (3.0 - 2.0 * t) * t * t;
}
} // namespace storm::ship
