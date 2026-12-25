#pragma once

#include "storm_glm.h"

#include <cmath>

namespace storm::ship
{
inline constexpr float kWaterHeightMiss = 1e-3f; // metres

// Local height at which the hull side at local (x, z) meets the sea: the sea's height under the point (`sea(x, z)`, in
// the world), brought into the hull's frame along its local up. A few fixed-point steps from `y`: the sea varies slowly
// over a hull's beam, and each step's miss is the last one's times the sea's slope and the hull's heel. One below
// kWaterHeightMiss is therefore the last.
template <class Sea> float WaterHeightAt(const glm::mat4 &world, const Sea &sea, float x, float z, float y)
{
    const float up = world[1][1]; // world y per local y, > 0
    for (int step = 0; step < 3; ++step)
    {
        const glm::vec3 p = storm::math::transformPoint(world, glm::vec3(x, y, z));
        const float miss = (p.y - sea(p.x, p.z)) / up;
        y -= miss;
        if (std::fabs(miss) < kWaterHeightMiss)
            break;
    }
    return y;
}
} // namespace storm::ship
