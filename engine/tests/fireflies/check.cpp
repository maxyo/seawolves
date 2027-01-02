// A green place's fireflies (location/src/fireflies.hpp): always before the camera, never a jump that shows.
#include "fireflies.hpp"

#include <catch2/catch.hpp>

using storm::location::Fireflies;

static const glm::vec3 kAhead(0.0f, 0.0f, 1.0f);

TEST_CASE("they stay by the camera wherever it is")
{
    Fireflies flies;
    for (const glm::vec3 &eye : {glm::vec3(0.0f), glm::vec3(830.0f, 12.0f, -4100.0f)})
    {
        flies.Update(0.016f, eye, kAhead, 1.0f);
        for (const auto &fly : flies.all())
            CHECK(glm::distance(fly.pos, eye) < 2.2f * Fireflies::kReach);
    }
}

TEST_CASE("one that changes sides of the box is out of sight there")
{
    Fireflies flies;
    glm::vec3 eye(5.0f, 1.0f, 2.0f);
    flies.Update(0.016f, eye, kAhead, 1.0f);
    int jumps = 0, seen = 0;
    for (int frame = 0; frame < 3000; ++frame)
    {
        const auto before = flies.all();
        eye += glm::vec3(0.05f, 0.0f, 0.02f); // a run
        flies.Update(0.016f, eye, kAhead, 1.0f);
        for (size_t i = 0; i < before.size(); ++i)
        {
            seen += before[i].alpha > 0.1f;
            if (glm::distance(before[i].pos, flies.all()[i].pos) < 0.2f)
                continue;
            ++jumps;
            CHECK(before[i].alpha < 0.05f);
            CHECK(flies.all()[i].alpha < 0.05f);
        }
    }
    CHECK(jumps > 50);
    CHECK(seen > 3000);
}

TEST_CASE("none shows by day")
{
    Fireflies flies;
    flies.Update(0.016f, {}, kAhead, 0.0f);
    for (const auto &fly : flies.all())
        CHECK(fly.alpha == 0.0f);
}
