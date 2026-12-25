#pragma once
// The bounds of a skinned mesh in its current pose. The mesh file's sphere is the bind pose's, around the standing
// figure; a pose moves the vertices away from it (a death animation throws the body about 2 m from the character's
// root), and the node's visibility and shadow-caster tests take the node's sphere. Each bone gets once the box of
// the bind-pose vertices it moves; per pose the boxes' corners go through their bones' matrices (a transformed box
// holds the transformed vertices) and the posed sphere encloses them.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

#include "skinning.hpp"

namespace storm::model
{
struct PoseSphere
{
    glm::vec3 center{0.0f};
    float radius = -1.0f; // < 0: no bone moves a vertex
};

// The sphere around two spheres.
inline PoseSphere Enclosing(const PoseSphere &a, const PoseSphere &b)
{
    const float d = glm::length(b.center - a.center);
    if (d + b.radius <= a.radius)
        return a;
    if (d + a.radius <= b.radius)
        return b;
    const float r = 0.5f * (d + a.radius + b.radius);
    return {a.center + (b.center - a.center) * ((r - a.radius) / d), r};
}

// The bind-pose box of the vertices each bone moves, from all the mesh's vertex buffers. A vertex counts for each of
// its bones (one byte each in GEOS::AVERTEX0::boneid; the third and fourth only when they weigh): a blended vertex
// lies between its bones' transforms of it.
class BoneBoxes
{
  public:
    explicit BoneBoxes(size_t bones) : lo_(bones, glm::vec3(INFINITY)), hi_(bones, glm::vec3(-INFINITY))
    {
    }
    void Add(const glm::vec3 &p, uint32_t boneid, const float (&weight)[3])
    {
        const bool more = weight[2] != 0.0f || skinning::fourthWeight(weight) != 0.0f;
        for (int b = 0; b < (more ? 4 : 2); ++b)
        {
            const uint32_t bone = (boneid >> (8 * b)) & 0xffu;
            if (bone < lo_.size())
            {
                lo_[bone] = glm::min(lo_[bone], p);
                hi_[bone] = glm::max(hi_[bone], p);
            }
        }
    }
    bool Empty() const
    {
        return lo_.empty();
    }
    // The sphere around the boxes moved by their bones' skinning matrices (`matrices[bone]`, those the skinning kernel
    // applies: skinning.hpp; it negates x after blending, so does this).
    PoseSphere Posed(const glm::mat4 *matrices) const
    {
        glm::vec3 lo(INFINITY), hi(-INFINITY);
        for (size_t bone = 0; bone < lo_.size(); ++bone)
        {
            if (!(lo_[bone].x <= hi_[bone].x))
                continue; // the bone moves no vertex
            // The least and the greatest coordinates of the box's eight corners: each axis adds the least and the
            // greatest of its two sides.
            const glm::mat4 &m = matrices[bone];
            glm::vec3 least[3], greatest[3];
            for (int axis = 0; axis < 3; ++axis)
            {
                const glm::vec3 a = glm::vec3(m[axis]) * lo_[bone][axis], b = glm::vec3(m[axis]) * hi_[bone][axis];
                least[axis] = glm::min(a, b);
                greatest[axis] = glm::max(a, b);
            }
            lo = glm::min(lo, (least[0] + least[1]) + (least[2] + glm::vec3(m[3])));
            hi = glm::max(hi, (greatest[0] + greatest[1]) + (greatest[2] + glm::vec3(m[3])));
        }
        if (!(lo.x <= hi.x))
            return {};
        const glm::vec3 center = 0.5f * (lo + hi);
        return {{-center.x, center.y, center.z}, 0.5f * glm::length(hi - lo)}; // the skinning kernel turns x
    }

  private:
    std::vector<glm::vec3> lo_, hi_;
};
} // namespace storm::model
