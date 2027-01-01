#pragma once

// The broadside aim of games whose scripts drive the aiming camera (AI_MESSAGE_FIRE_CAMERA_RESET): the arithmetic
// of the aim point and of the crosshair balls, one per cannon, that chase their places in the volley's pattern.
// Distances are horizontal, from the camera; angles follow the engine's azimuth, x = sin, z = cos.

#include "storm_glm.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <span>
#include <vector>

namespace storm::sea_ai::aim
{
inline constexpr float kMinDistance = 25.0f; // the nearest aim
inline constexpr float kSliderHalf = 200.0f; // the distance slider runs over ±200 control units
inline constexpr float kAimLift = 2.0f;      // the aim point stands this high over the sea

inline float WrapPi(float angle)
{
    return std::remainder(angle, 2.0f * std::numbers::pi_v<float>);
}

// How far a ball flies before it meets the plane of the calm sea: fired `height` over it with `speed` at the elevation
// `angle`. A ship down in the trough of a swell has its guns under that plane: a ball too flat to rise to it counts to
// the top of its arc, where it comes nearest, and one fired downwards has no range.
inline float FireRange(float height, float speed, float angle, float gravity)
{
    const float climb = speed * std::sin(angle);
    const float time = (climb + std::sqrt(std::max(0.0f, climb * climb + 2.0f * gravity * height))) / gravity;
    return speed * std::cos(angle) * std::max(0.0f, time);
}

// The farthest aim of a board that reaches `maxFireDistance`.
inline float AimRange(float maxFireDistance)
{
    return std::max(maxFireDistance, kMinDistance + 1.0f);
}

inline float SliderToDistance(float slider, float range)
{
    return kMinDistance + (range - kMinDistance) * (slider + kSliderHalf) * 0.0025f;
}

inline float DistanceToSlider(float distance, float range)
{
    return std::clamp((distance - kMinDistance) * 400.0f / (range - kMinDistance) - kSliderHalf, -kSliderHalf,
                      kSliderHalf);
}

// The height slider of a locked aim (over -100..300): above 0 it lifts the aim with the distance, below 0 it lowers
// it towards the sea under the camera (at -100 the camera's own height less 3.5 m).
inline float SliderHeight(float slider, float distance, float cameraY)
{
    if (slider > 0.0f)
        return distance * slider * 0.0025f;
    if (slider < 0.0f)
    {
        const float k = -cameraY - 3.5f;
        return k - (slider + 100.0f) * k * 0.01f;
    }
    return 0.0f;
}

// A fort cannon `along` the aim's line and `across` it from the camera, the aim at `distance`: its score as the
// aim's target (smaller is better), none beyond 15 m across, nearer than 25 m or 25 m off the aim's distance.
inline std::optional<float> FortCannonScore(float along, float across, float distance)
{
    const float off = along - distance;
    if (along < kMinDistance || across > 15.0f || std::abs(off) > 25.0f)
        return std::nullopt;
    return across * across / 225.0f + off * off / 625.0f;
}

// A fort passed over by CannonTargetSwitch stays passed over while one of its cannons is ahead within 30 m of the
// aim's line and 50 m of its distance.
inline bool FortStaysPassedOver(float along, float across, float distance)
{
    return along > 0.0f && across <= 30.0f && std::abs(along - distance) <= 50.0f;
}

// A trace towards a target `distance` away sees it when it reaches within 1 % of the way, 2 m at most.
inline bool TraceSees(float reached, float distance)
{
    return distance > 0.001f && reached >= 1.0f - std::min(2.0f / distance, 0.01f);
}

// The aim's first distance: where the camera's heading leaves the circle of half the range around the ship.
inline float FirstDistance(const glm::vec3 &camera, float cameraAy, const glm::vec3 &ship, float range)
{
    const glm::vec2 v(camera.x - ship.x, camera.z - ship.z);
    const float b = glm::dot(glm::vec2(std::sin(cameraAy), std::cos(cameraAy)), v);
    const float r = std::max(range * 0.5f, kMinDistance);
    return std::max(std::sqrt(std::max(r * r + b * b - glm::dot(v, v), 0.0f)) - b, kMinDistance);
}

// A point by its horizontal distance from the ship, its azimuth from the board's axis and its height over the ship.
struct Polar
{
    float distance;
    float ay;
    float height;
};

// `axisAy`: the board's world azimuth (the ship's heading plus the board's direction).
inline Polar ToPolar(const glm::vec3 &p, const glm::vec3 &ship, float axisAy)
{
    const float dx = p.x - ship.x, dz = p.z - ship.z;
    return {std::sqrt(dx * dx + dz * dz), WrapPi(std::atan2(dx, dz) - axisAy), p.y - ship.y};
}

inline glm::vec3 FromPolar(const Polar &q, const glm::vec3 &ship, float axisAy)
{
    return {ship.x + std::sin(axisAy + q.ay) * q.distance, ship.y + q.height,
            ship.z + std::cos(axisAy + q.ay) * q.distance};
}

// Moves `from` towards `to` so that the three axes arrive together, the slowest at its full speed (per frame).
inline Polar Chase(Polar from, const Polar &to, float stepDistance, float stepAy, float stepHeight)
{
    if (!(stepDistance > 0.0f && stepAy > 0.0f && stepHeight > 0.0f))
        return from;
    const float dd = to.distance - from.distance, da = to.ay - from.ay, dh = to.height - from.height;
    const float frames = std::max({std::abs(dd) / stepDistance, std::abs(da) / stepAy, std::abs(dh) / stepHeight});
    if (frames == 0.0f)
        return from;
    const auto step = [frames](float x, float delta) {
        const float s = std::abs(delta) / frames;
        return delta > 0.0f ? x + std::min(s, delta) : x - std::min(s, -delta);
    };
    return {step(from.distance, dd), step(from.ay, da), step(from.height, dh)};
}

// `ay` moved by whole turns to within half a turn of `near`.
inline float NearestTurn(float ay, float near)
{
    return near + WrapPi(ay - near);
}

// Where each cannon's ball belongs around the aim `aim`: the board's cannon layout (ship-local positions) about its
// centre, shrunk by 1 - density, turned to face the aim from the ship. A locked target halves the spread along the
// hull. `boardDir`: the board's direction on the ship.
inline std::vector<glm::vec3> Pattern(std::span<const glm::vec3> cannonsLocal, const glm::vec3 &aim,
                                      const glm::vec3 &ship, float boardDir, float density, bool locked)
{
    glm::vec3 centre(0.0f);
    for (const auto &c : cannonsLocal)
        centre += c;
    if (!cannonsLocal.empty())
        centre /= static_cast<float>(cannonsLocal.size());
    const float theta = std::atan2(aim.x - ship.x, aim.z - ship.z) - boardDir;
    const float k = 1.0f - std::clamp(density, 0.0f, 1.0f);
    const float sB = std::sin(boardDir), cB = std::cos(boardDir);
    const float s = std::sin(theta), c = std::cos(theta);
    std::vector<glm::vec3> out;
    out.reserve(cannonsLocal.size());
    for (const auto &cannon : cannonsLocal)
    {
        glm::vec3 o = (cannon - centre) * k;
        if (locked)
        {
            const float p = o.x * cB - o.z * sB;
            o.x -= p * cB * 0.5f;
            o.z += p * sB * 0.5f;
        }
        out.emplace_back(aim.x + o.z * s + o.x * c, aim.y + o.y, aim.z + o.z * c - o.x * s);
    }
    return out;
}

// A ball's size swells for SizeEasingTimerMax seconds after its cannon fires, by up to SizeEasingMax at half time.
inline float FireSwell(float elapsed, float duration, float swell)
{
    const float x = elapsed / duration;
    return 1.0f + 4.0f * swell * x * (1.0f - x);
}

// The world sizes of a ball (by its distance from the camera) and of the aim's centre mark.
inline float BallSize(float cameraDistance, float range, float swell)
{
    return ((cameraDistance - kMinDistance) * 1.2f / (range - kMinDistance) + 0.85f) * swell;
}

inline float CentreSize(float cameraDistance, float range, float sizeMin, float sizeMax)
{
    return (cameraDistance - kMinDistance) * (sizeMax - sizeMin) / (range - kMinDistance) + sizeMin;
}

} // namespace storm::sea_ai::aim
