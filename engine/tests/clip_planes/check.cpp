#include "clip_planes.hpp"

#include <catch2/catch.hpp>

using storm::render::ClipPlanes;

namespace
{
// The side of the device's plane a world point lies on once it is drawn relative to the camera.
float Side(const ClipPlanes &planes, const glm::vec3 &point, const glm::vec3 &camera)
{
    const glm::vec3 offset = -camera;
    const glm::vec4 plane = planes.Moved(0, offset);
    return glm::dot(glm::vec3(plane), point + offset) + plane.w;
}
} // namespace

TEST_CASE("a clip plane of the world cuts the same points wherever the camera stands")
{
    ClipPlanes planes;
    const float water[4] = {0.0f, 1.0f, 0.0f, -2.0f}; // above y = 2
    REQUIRE(planes.Set(0, water));
    REQUIRE(planes.IsSet(0));
    REQUIRE_FALSE(planes.IsSet(1));
    // A camera under the plane (a reflection's mirrored eye), one above it, one at the origin.
    for (const glm::vec3 camera : {glm::vec3(10.0f, -5.0f, 3.0f), glm::vec3(-40.0f, 30.0f, 7.0f), glm::vec3(0.0f)})
    {
        CHECK(Side(planes, {0.0f, 1.0f, 0.0f}, camera) == Approx(-1.0f));
        CHECK(Side(planes, {25.0f, 3.5f, -8.0f}, camera) == Approx(1.5f));
        CHECK(Side(planes, {camera.x, camera.y + 0.5f, camera.z}, camera) == Approx(camera.y + 0.5f - 2.0f));
    }
}

TEST_CASE("a slanted clip plane keeps its distances")
{
    ClipPlanes planes;
    const float slanted[4] = {0.6f, 0.0f, 0.8f, 5.0f};
    REQUIRE(planes.Set(0, slanted));
    const glm::vec3 point(3.0f, 9.0f, -4.0f); // 0.6 * 3 - 0.8 * 4 + 5 = 3.6
    CHECK(Side(planes, point, {100.0f, 20.0f, -300.0f}) == Approx(3.6f));
}

TEST_CASE("the device has six clip planes")
{
    ClipPlanes planes;
    const float plane[4] = {0.0f, 1.0f, 0.0f, 0.0f};
    CHECK(planes.Set(5, plane));
    CHECK_FALSE(planes.Set(6, plane));
}
