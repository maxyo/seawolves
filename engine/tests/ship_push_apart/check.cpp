// Ships that are in each other are pushed apart until their hulls are clear (src/libs/touch/src/push_apart.hpp).
#include "push_apart.hpp"

#include <catch2/catch.hpp>

namespace
{
constexpr float kStep = 0.02f; // metres a step, as TOUCH::FakeTouch makes them

// Steps until the centres are `clear` metres apart on the water, or -1 when they never are.
int StepsApart(glm::vec3 our, glm::vec3 other, float heading, float clear)
{
    for (int step = 0; step < 10000; ++step)
    {
        if (std::hypot(other.x - our.x, other.z - our.z) >= clear)
            return step;
        const glm::vec3 way = storm::touch::PushDirection(our, other, heading);
        our -= way * (kStep * 0.7f);
        other += way * (kStep * 0.3f);
    }
    return -1;
}
} // namespace

TEST_CASE("ship_push_apart")
{
    // Ships of one place, one of them higher on a wave: apart in as many steps as the way takes.
    const int oneCentre = StepsApart({270.0f, -4.0f, -926.0f}, {270.0f, -3.3f, -926.0f}, 0.6f, 15.0f);
    REQUIRE(oneCentre > 0);
    REQUIRE(oneCentre < 800);
    const int nearCentre = StepsApart({270.2f, -4.0f, -926.3f}, {270.2004f, -3.3f, -926.2996f}, 0.6f, 15.0f);
    REQUIRE(nearCentre > 0);
    REQUIRE(nearCentre < 800);
    // Ships of one centre part across the keel, and the heights never count.
    const glm::vec3 across = storm::touch::PushDirection({}, {0.0f, 5.0f, 0.0f}, 0.0f);
    REQUIRE(across.x == 1.0f);
    REQUIRE(across.z == 0.0f);
    REQUIRE(storm::touch::PushDirection({}, {3.0f, 9.0f, 0.0f}, 1.0f) == glm::vec3(1.0f, 0.0f, 0.0f));
}
