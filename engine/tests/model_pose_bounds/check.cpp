// A skinned mesh's bounds in its pose (src/libs/model/src/skinned_bounds.hpp, MODELR::UpdatePoseBounds): the mesh is
// posed by the engine's skinning kernel, and every posed vertex must lie in the posed sphere, also when the pose throws
// the mesh 2 m from the model's origin, as a death animation does. The node's view test (node_cull.hpp) then keeps a
// mesh of which only the thrown part is in view.
#include "node_cull.hpp"
#include "skinned_bounds.hpp"
#include "skinning.hpp"

#include <array>
#include <cmath>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

#include <catch2/catch.hpp>

namespace
{
// A standing figure 1.8 m tall on two bones: legs (bone 0) below 0.9 m, the rest (bone 1) above; the middle ring
// blended.
std::vector<storm::skinning::Source> Figure()
{
    std::vector<storm::skinning::Source> v;
    for (int ring = 0; ring <= 18; ++ring)
        for (int k = 0; k < 8; ++k)
        {
            const float y = 0.1f * static_cast<float>(ring);
            const float a = 0.785398f * static_cast<float>(k);
            storm::skinning::Source s{};
            s.pos[0] = 0.25f * std::cos(a);
            s.pos[1] = y;
            s.pos[2] = 0.15f * std::sin(a);
            s.weight[0] = ring == 9 ? 0.5f : 1.0f;
            s.weight[1] = 1.0f - s.weight[0];
            s.boneid = ring < 9 ? 0u : ring == 9 ? (0u | 1u << 8) : 1u;
            v.push_back(s);
        }
    return v;
}

std::vector<glm::vec3> Posed(const std::vector<storm::skinning::Source> &src, const std::array<glm::mat4, 2> &bones)
{
    std::vector<storm::skinning::Target> dst(src.size());
    storm::skinning::skinScalar(src.data(), dst.data(), bones.data(), sizeof(glm::mat4), src.size());
    std::vector<glm::vec3> out;
    for (const auto &t : dst)
        out.emplace_back(t.pos[0], t.pos[1], t.pos[2]);
    return out;
}

storm::model::PoseSphere Bounds(const std::vector<storm::skinning::Source> &src, const std::array<glm::mat4, 2> &bones)
{
    storm::model::BoneBoxes boxes(bones.size());
    for (const auto &s : src)
        boxes.Add(glm::vec3(s.pos[0], s.pos[1], s.pos[2]), s.boneid, s.weight);
    return boxes.Posed(bones.data());
}

bool Encloses(const storm::model::PoseSphere &s, const std::vector<glm::vec3> &points)
{
    for (const glm::vec3 &p : points)
        if (glm::length(p - s.center) > s.radius + 1e-4f)
            return false;
    return true;
}
} // namespace

TEST_CASE("model_pose_bounds")
{
    const auto figure = Figure();
    // The kernel negates x: the matrices of the bind pose mirror x so the figure stands as stored.
    const glm::mat4 mirror = glm::scale(glm::mat4(1.0f), {-1.0f, 1.0f, 1.0f});

    SECTION("bind pose: the posed sphere is the figure's")
    {
        const std::array<glm::mat4, 2> bones{mirror, mirror};
        const auto posed = Posed(figure, bones);
        const auto sphere = Bounds(figure, bones);
        CHECK(Encloses(sphere, posed));
        CHECK(sphere.radius < 1.0f);
    }
    SECTION("a death pose: the body lies 2 m from the origin; the sphere follows it, the bind pose's would not")
    {
        // Both bones laid flat (90 degrees about x) and thrown 2 m along +z: a body lying on the ground ahead.
        const glm::mat4 lie = glm::translate(glm::mat4(1.0f), {0.0f, 0.15f, 2.0f}) *
                              glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f)) * mirror;
        const std::array<glm::mat4, 2> bones{lie, lie};
        const auto posed = Posed(figure, bones);
        const auto sphere = Bounds(figure, bones);
        CHECK(Encloses(sphere, posed));
        const auto bind = Bounds(figure, {mirror, mirror});
        CHECK_FALSE(Encloses(bind, posed));

        // The view's plane z = 2.5 (outside below it): only the lying body's far end reaches into the view.
        const glm::vec3 n(0.0f, 0.0f, -1.0f);
        const float d = -2.5f;
        const glm::mat4 model(1.0f);
        const auto local = storm::model::ToMeshFrame(model, n, d, storm::model::MatrixScale(model));
        CHECK(glm::dot(local.normal, sphere.center) - local.d <= sphere.radius); // kept
        CHECK(glm::dot(local.normal, bind.center) - local.d > bind.radius);      // the bind sphere dropped it
    }
    SECTION("blended vertices between two bones far apart stay inside")
    {
        const std::array<glm::mat4, 2> bones{mirror, glm::translate(glm::mat4(1.0f), {1.5f, -0.5f, 0.7f}) * mirror};
        CHECK(Encloses(Bounds(figure, bones), Posed(figure, bones)));
    }
    SECTION("a mesh with vertices that are not animated: the sphere also holds the file's (Enclosing)")
    {
        const storm::model::PoseSphere moved{{0.0f, 0.2f, 2.0f}, 1.0f}, file{{0.0f, 0.9f, 0.0f}, 0.9f};
        const auto both = storm::model::Enclosing(moved, file);
        CHECK(Encloses(both, {{0.0f, 1.8f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.2f, 3.0f}, {1.0f, 0.2f, 2.0f}}));
        CHECK(both.radius < moved.radius + file.radius + glm::length(moved.center - file.center));
    }
    SECTION("the sphere is that of the boxes' eight corners each")
    {
        const std::array<glm::mat4, 2> bones{glm::rotate(glm::mat4(1.0f), 0.7f, glm::vec3(0.3f, -0.8f, 0.5f)) * mirror,
                                             glm::translate(glm::mat4(1.0f), {0.4f, -1.5f, 0.9f}) *
                                                 glm::rotate(glm::mat4(1.0f), 2.1f, glm::vec3(-0.6f, 0.2f, 0.7f))};
        glm::vec3 boxLo[2] = {glm::vec3(1e9f), glm::vec3(1e9f)}, boxHi[2] = {glm::vec3(-1e9f), glm::vec3(-1e9f)};
        for (const auto &s : figure)
            for (int k = 0; k < 2; ++k) // the first two bones count at any weight, as in Add
            {
                const uint32_t bone = s.boneid >> (8 * k) & 0xff;
                boxLo[bone] = glm::min(boxLo[bone], glm::vec3(s.pos[0], s.pos[1], s.pos[2]));
                boxHi[bone] = glm::max(boxHi[bone], glm::vec3(s.pos[0], s.pos[1], s.pos[2]));
            }
        glm::vec3 lo(1e9f), hi(-1e9f);
        for (int bone = 0; bone < 2; ++bone)
            for (int corner = 0; corner < 8; ++corner)
            {
                const glm::vec3 p(corner & 1 ? boxHi[bone].x : boxLo[bone].x,
                                  corner & 2 ? boxHi[bone].y : boxLo[bone].y,
                                  corner & 4 ? boxHi[bone].z : boxLo[bone].z);
                glm::vec3 c(bones[bone] * glm::vec4(p, 1.0f));
                c.x = -c.x; // as the kernel
                lo = glm::min(lo, c);
                hi = glm::max(hi, c);
            }
        const auto sphere = Bounds(figure, bones);
        CHECK(glm::length(sphere.center - 0.5f * (lo + hi)) < 1e-6f);
        CHECK(std::fabs(sphere.radius - 0.5f * glm::length(hi - lo)) < 1e-6f);
    }
}
