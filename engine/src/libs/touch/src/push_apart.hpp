#pragma once
// The way two ships that are in each other are pushed apart (TOUCH::FakeTouch), one step after another until their
// hulls are clear. Each step must add to the distance between them on the water, or the steps never end.

#include "storm_glm.h"

#include <cmath>

namespace storm::touch
{

// Centres nearer than this (metres) give no way of their own.
inline constexpr float kSameCentre = 0.001f;

// The unit vector on the water from our ship to the other one: their heights differ with the waves and have no part
// in it. Ships with one centre part across our keel (heading: our yaw), where a hull is narrowest.
inline glm::vec3 PushDirection(const glm::vec3 &our, const glm::vec3 &other, float heading)
{
    const glm::vec3 way{other.x - our.x, 0.0f, other.z - our.z};
    if (math::lengthSquared(way) < kSameCentre * kSameCentre)
        return {std::cos(heading), 0.0f, -std::sin(heading)};
    return math::normalizeOrZero(way);
}

} // namespace storm::touch
