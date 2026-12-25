#pragma once
// The view-plane tests of a model node (NODER::Draw): a node's radii are its mesh's own, while its matrix may scale
// the mesh (Caribbean Legend's placed props: 0.8..3x), so the world tests take the radii at the matrix's largest
// scale and the planes go into the mesh's frame scaled to its units.
#include <algorithm>

#include <glm/glm.hpp>

namespace storm::model
{
// Whether a sphere keeps clear of the segment from src to src + dir: a trace need not look at the mesh it bounds.
inline bool SphereOffSegment(const glm::vec3 &center, float radius, const glm::vec3 &src, const glm::vec3 &dir)
{
    const glm::vec3 to = center - src;
    const float along = glm::dot(to, dir), length2 = glm::dot(dir, dir);
    if (along < 0.0f)
        return glm::dot(to, to) > radius * radius; // behind the start
    if (along > length2)
        return glm::dot(to - dir, to - dir) > radius * radius; // beyond the end
    const glm::vec3 off = glm::cross(to, dir);
    return glm::dot(off, off) > length2 * radius * radius;
}

// The largest length of the matrix's three axes.
inline float MatrixScale(const glm::mat4 &m)
{
    return std::max({glm::length(glm::vec3(m[0])), glm::length(glm::vec3(m[1])), glm::length(glm::vec3(m[2]))});
}

struct LocalPlane
{
    glm::vec3 normal;
    float d;
};

// The world plane n.w - d (outside where positive) in the frame of a mesh drawn with m: n.(M v + t) - d =
// (M^T n).v - (d - n.t), divided by the matrix's scale, so a mesh point's value is its world distance in mesh units
// (exact without scale, conservative for a scale that differs per axis).
inline LocalPlane ToMeshFrame(const glm::mat4 &m, const glm::vec3 &n, float d, float scale)
{
    const glm::vec3 normal(glm::dot(glm::vec3(m[0]), n), glm::dot(glm::vec3(m[1]), n), glm::dot(glm::vec3(m[2]), n));
    return {normal / scale, (d - glm::dot(n, glm::vec3(m[3]))) / scale};
}
} // namespace storm::model
