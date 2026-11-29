#pragma once

// The aiming camera's azimuth from the ship's bow, kept within the limits the sea AI gives
// (MSG_FIRE_CAMERA_SET_CAMERA_AY_LIMITS: the aimed board's fire zone), all over 0..2 pi.

#include <algorithm>
#include <cmath>
#include <numbers>

namespace storm::sea_cameras
{
inline constexpr float kTurn = 2.0f * std::numbers::pi_v<float>;
// Until the sea AI says otherwise: an eighth of a turn either side of the bow.
inline constexpr float kDefaultMinAy = 7.0f * std::numbers::pi_v<float> / 4.0f;
inline constexpr float kDefaultMaxAy = std::numbers::pi_v<float> / 4.0f;

inline float WrapAngle(float angle)
{
    return std::remainder(angle, kTurn);
}

// One step into 0..2 pi.
inline float WrapTurn(float ay)
{
    if (ay < 0.0f)
        return ay + kTurn;
    if (ay > kTurn)
        return ay - kTurn;
    return ay;
}

// Whether `ay` lies in the range from `min` to `max`, which may pass through 0.
inline bool WithinAy(float ay, float min, float max)
{
    return min <= max ? (ay >= min && ay <= max) : (ay <= max || ay >= min);
}

// `ay` held within the range; in the gap of a range through 0 it goes to the nearer side by the bow's half.
inline float LimitAy(float ay, float min, float max)
{
    if (min <= max)
        return ay < min ? min : (ay > max ? max : ay);
    if (WithinAy(ay, min, max))
        return ay;
    return ay <= std::numbers::pi_v<float> ? max : min;
}
// The aiming camera's pitch easing towards the aim (rad): a dead zone of 3/4 of clamp(0.08 fov, 0.003, 6 degrees),
// then 1 - exp(-6 t) of the rest per frame.
inline float FollowPitch(float pitch, float wanted, float fov, float seconds)
{
    const float err = wanted - pitch;
    const float dead = std::clamp(fov * 0.08f, 0.003f, 0.10471976f) * 0.75f;
    const float k = 1.0f - std::exp(-6.0f * seconds);
    return pitch + std::copysign(std::max(std::abs(err) - dead, 0.0f) * k, err);
}
} // namespace storm::sea_cameras
