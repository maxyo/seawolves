// The follow camera's own answer to a shot, as Caribbean Legend's engine gives it (shot_effects.hpp, camera message
// "shot"): a recoil of damped springs (pitch, yaw, roll, a step back) and a short fading shake.
#pragma once

#include <cmath>
#include <cstdint>
#include <numbers>
#include <string>

namespace storm::location
{

struct ShotCameraProfile
{
    bool recoil = false;
    float pitchDeg = 0, yawDeg = 0, rollDeg = 0, backM = 0, frequencyHz = 0, damping = 1, maxPitchDeg = 0,
          maxYawDeg = 0;
    bool shake = false;
    float durationS = 0, offsetM = 0, angleDeg = 0, shakeHz = 0;
};

// One spring channel: position and velocity, stepped by the exact solution of x'' + 2zw x' + w^2 x = 0
// (0x1405c62a0); it rests at zero once both are negligible.
struct RecoilSpring
{
    float x = 0, v = 0;

    void Step(float dt, float frequencyHz, float damping)
    {
        if (dt <= 0.0f)
            return;
        const double w = frequencyHz * 2.0 * std::numbers::pi, z = damping, x0 = x, v0 = v, t = dt;
        double xt, vt;
        if (std::fabs(z - 1.0) < 1e-4)
        {
            const double c = x0 * w + v0, e = std::exp(-w * t);
            xt = (c * t + x0) * e;
            vt = (v0 - c * w * t) * e;
        }
        else if (z > 1.0)
        {
            const double s = std::sqrt(z * z - 1.0) * w, r1 = s - z * w, r2 = -z * w - s;
            const double b = (v0 - r2 * x0) / (r1 - r2), e1 = std::exp(r1 * t), e2 = std::exp(r2 * t);
            xt = (x0 - b) * e2 + b * e1;
            vt = (x0 - b) * r2 * e2 + b * r1 * e1;
        }
        else
        {
            const double wd = std::sqrt(1.0 - z * z) * w, b = (x0 * z * w + v0) / wd, e = std::exp(-z * w * t);
            const double c = std::cos(wd * t), sn = std::sin(wd * t);
            xt = (x0 * c + b * sn) * e;
            vt = (v0 * c - (b * z * w + wd * x0) * sn) * e;
        }
        x = static_cast<float>(xt);
        v = static_cast<float>(vt);
        if (std::fabs(x) < 1e-6f && std::fabs(v) < 1e-5f)
            x = v = 0.0f;
    }

    // Within +-limit, the velocity stopped only when it points further out (0x1405c6560); no limit: no motion.
    void Clamp(float limit)
    {
        if (limit <= 0.0f)
        {
            x = v = 0.0f;
            return;
        }
        if (std::fabs(x) > limit)
        {
            x = std::copysign(limit, x);
            if (x * v > 0.0f)
                v = 0.0f;
        }
    }

    // A kick whose peak, critically damped, is `amplitude` (v0 = A w e)
    void Kick(float amplitude, float frequencyHz)
    {
        v += amplitude * frequencyHz * static_cast<float>(2.0 * std::numbers::pi * std::numbers::e);
    }

    bool Resting() const
    {
        return x == 0.0f && v == 0.0f;
    }
};

} // namespace storm::location
