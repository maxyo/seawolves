// A model node's view-plane tests (src/libs/model/src/node_cull.hpp, used by NODER::Draw) on a mesh its matrix
// scales: a placed prop straddling a plane of the view stays drawn, one wholly outside goes.
#include "node_cull.hpp"

#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

#include <catch2/catch.hpp>

namespace
{
// The value the geometry's own test takes for a mesh point (outside the plane where above its radius).
float MeshDistance(const storm::model::LocalPlane &plane, const glm::vec3 &point)
{
    return glm::dot(plane.normal, point) - plane.d;
}
} // namespace

TEST_CASE("model_cull")
{
    using namespace storm::model;
    // The view's plane x = 10, outside beyond it; a mesh of radius 1 about its origin, turned 90 degrees.
    const glm::vec3 n(1.0f, 0.0f, 0.0f);
    const float d = 10.0f;
    const float meshRadius = 1.0f;
    const glm::mat4 turn = glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f));

    SECTION("scaled twice: 2 m round, its centre 1.5 m past the plane, it still reaches into the view")
    {
        const glm::mat4 m = glm::scale(glm::translate(glm::mat4(1.0f), {11.5f, 0.0f, 3.0f}) * turn, glm::vec3(2.0f));
        const float scale = MatrixScale(m);
        CHECK(std::fabs(scale - 2.0f) < 1e-5f);
        const glm::vec3 centre(m[3]);
        CHECK(glm::dot(n, centre) - d <= meshRadius * scale); // the node's world test keeps it
        const LocalPlane local = ToMeshFrame(m, n, d, scale);
        CHECK(std::fabs(MeshDistance(local, glm::vec3(0.0f)) - 0.75f) < 1e-5f); // 1.5 m in mesh units
        CHECK(MeshDistance(local, glm::vec3(0.0f)) <= meshRadius);              // the geometry's test keeps it
        // A mesh point maps to its world distance over the scale.
        const glm::vec3 point(0.3f, -0.2f, 0.9f);
        const glm::vec3 world(m * glm::vec4(point, 1.0f));
        CHECK(std::fabs(MeshDistance(local, point) - (glm::dot(n, world) - d) / scale) < 1e-5f);
    }
    SECTION("scaled twice, its centre 2.5 m past the plane: wholly outside, it goes")
    {
        const glm::mat4 m = glm::scale(glm::translate(glm::mat4(1.0f), {12.5f, 0.0f, 0.0f}) * turn, glm::vec3(2.0f));
        const LocalPlane local = ToMeshFrame(m, n, d, MatrixScale(m));
        CHECK(MeshDistance(local, glm::vec3(0.0f)) > meshRadius);
    }
    SECTION("unscaled: the plane in the mesh's frame is the world plane moved and turned, distances unchanged")
    {
        const glm::mat4 m = glm::translate(glm::mat4(1.0f), {11.5f, 0.0f, 3.0f}) * turn;
        const float scale = MatrixScale(m);
        CHECK(std::fabs(scale - 1.0f) < 1e-5f);
        const LocalPlane local = ToMeshFrame(m, n, d, scale);
        CHECK(std::fabs(MeshDistance(local, glm::vec3(0.0f)) - 1.5f) < 1e-5f);
        CHECK(MeshDistance(local, glm::vec3(0.0f)) > meshRadius); // 1.5 m past with a 1 m radius: culled, as before
    }
}

TEST_CASE("a trace skips a sphere clear of the segment, not one the segment enters")
{
    using storm::model::SphereOffSegment;
    const glm::vec3 src(1.0f, 2.0f, 3.0f), dir(0.0f, 0.0f, 10.0f);
    const auto off = [&](const glm::vec3 &offset) { return SphereOffSegment(src + offset, 1.0f, src, dir); };
    CHECK_FALSE(off({0.9f, 0.0f, 5.0f}));
    CHECK(off({1.1f, 0.0f, 5.0f}));
    CHECK_FALSE(off({0.0f, 0.0f, -0.9f})); // holds the start
    CHECK(off({0.0f, 0.0f, -1.1f}));       // on the line, behind the start
    CHECK_FALSE(off({0.0f, 0.0f, 10.9f})); // holds the end
    CHECK(off({0.0f, 0.0f, 11.1f}));       // on the line, beyond the end
    CHECK(off({0.8f, 0.0f, 10.8f}));
}
