#pragma once
// The view-plane tests of a model node (NODER::Draw): a node's radii are its mesh's own, while its matrix may scale
// the mesh (Caribbean Legend's placed props: 0.8..3x), so the world tests take the radii at the matrix's largest
// scale and the planes go into the mesh's frame scaled to its units.
#include <algorithm>

#include <glm/glm.hpp>

namespace storm::model
{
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
