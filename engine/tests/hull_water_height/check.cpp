// Where a hull's side meets the sea (src/libs/ship/src/water_height.hpp): stopping at a small miss leaves the height of
// all three steps, but for what the steps left out could still move it, and asks the sea less often.
#include "water_height.hpp"

#include <random>

#include <catch2/catch.hpp>

TEST_CASE("hull_water_height")
{
    std::mt19937 random(5);
    std::uniform_real_distribution<float> along(-25.0f, 25.0f), beam(-6.0f, 6.0f), heel(-0.5f, 0.5f), yaw(0.0f, 6.28f);
    std::uniform_real_distribution<float> start(-3.0f, 3.0f), phase(0.0f, 6.28f), swell(0.0f, 2.0f);
    int asked = 0, asked_always = 0;
    float worst = 0.0f;
    for (int n = 0; n < 20000; ++n)
    {
        const float high = swell(random), at = phase(random);
        const auto sea = [&](float x, float z) {
            return high * std::sin(0.07f * x + 0.05f * z + at) + 0.1f * std::sin(0.4f * x - 0.3f * z);
        };
        const float slope = high * std::hypot(0.07f, 0.05f) + 0.1f * std::hypot(0.4f, 0.3f);
        const float roll = heel(random), pitch = 0.3f * heel(random);
        const glm::mat4 world = storm::math::translation(along(random), 0.0f, along(random)) *
                                storm::math::rotationY(yaw(random)) * storm::math::rotationX(pitch) *
                                storm::math::rotationZ(roll);
        const float x = beam(random), z = along(random), from = start(random);

        const auto counted = [&](float sx, float sz) { return ++asked, sea(sx, sz); };
        const float got = storm::ship::WaterHeightAt(world, counted, x, z, from);

        float want = from;
        for (int step = 0; step < 3; ++step, ++asked_always)
        {
            const glm::vec3 p = storm::math::transformPoint(world, glm::vec3(x, want, z));
            want -= (p.y - sea(p.x, p.z)) / world[1][1];
        }
        // A step shrinks the miss by the slope times the tilt; at most two steps were left out.
        const float shrink = slope * std::hypot(world[1][0], world[1][2]) / world[1][1];
        const float allowed = storm::ship::kWaterHeightMiss * shrink * (1.0f + shrink) + 2e-5f;
        worst = std::max(worst, std::fabs(got - want) / allowed);
    }
    CHECK(worst <= 1.0f);
    CHECK(asked < asked_always);
}
