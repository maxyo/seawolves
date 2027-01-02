#include "storm/fx/cloud_shade.hpp"

#include <algorithm>
#include <cmath>

namespace storm::fx
{
namespace
{
// A cloud's shadow leaves the sky's light and part of the sun's: cumulus seen from below is bright.
constexpr float kDarkest = 0.70f;
// Under a low sun the shadows would stretch without end; the light is the haze's by then.
constexpr float kLowestSun = 0.16f, kFullSun = 0.38f;
// The noise a cloud's edge begins at under a clear and a covered sky, and how wide it is: between them the share of
// the ground in shade is about the clouds' share of the sky.
constexpr float kClearEdge = 0.63f, kCoveredEdge = 0.13f, kEdge = 0.20f;
// Cells the noise is moved by: its lattice's hash is 0 at its own origin, where most places lie.
constexpr double kLatticeStart = 97.4;
// A sky closed by clouds has no patches of sun between them.
constexpr float kBroken = 0.75f;
} // namespace

glm::vec4 CloudShadeLook(const CloudShadeInput &input)
{
    const float cover = std::clamp(input.cover, 0.0f, 1.0f);
    const float strength = kDarkest * glm::smoothstep(kLowestSun, kFullSun, input.sun_dir.y) *
                           glm::smoothstep(0.0f, 0.15f, cover) * (1.0f - glm::smoothstep(kBroken, 1.0f, cover)) *
                           std::clamp(input.sun_shown, 0.0f, 1.0f);
    const float edge = glm::mix(kClearEdge, kCoveredEdge, cover);
    return {strength, edge, edge + kEdge, 0.0f};
}

CloudShadeRows CloudShadeUniform(const CloudShadeInput &input, const std::array<float, 16> &view,
                                 const glm::vec3 &origin)
{
    CloudShadeRows rows{};
    rows[2] = CloudShadeLook(input);
    if (rows[2].x <= 0.0f)
        return rows;
    // The place where the ray to the sun leaves the sea's level: x - y sun.x / sun.y, and z the same way.
    const std::array<glm::vec3, 2> along{glm::vec3(1.0f, -input.sun_dir.x / input.sun_dir.y, 0.0f) / kCloudShadeCell,
                                         glm::vec3(0.0f, -input.sun_dir.z / input.sun_dir.y, 1.0f) / kCloudShadeCell};
    for (size_t i = 0; i < 2; ++i)
    {
        // A view point p is the world's (p - t) R^T + origin: a row's turn into view, then its offset.
        const glm::vec3 &a = along[i];
        glm::vec3 turned;
        for (int j = 0; j < 3; ++j)
            turned[j] = a.x * view[size_t(j)] + a.y * view[size_t(4 + j)] + a.z * view[size_t(8 + j)];
        double offset = glm::dot(glm::dvec3(a), glm::dvec3(origin)) -
                        glm::dot(glm::dvec3(turned), glm::dvec3(view[12], view[13], view[14])) -
                        input.shift[int(i)] / kCloudShadeCell + kLatticeStart;
        offset -= std::floor(offset / kCloudShadePeriod) * kCloudShadePeriod; // the shader's precision
        rows[i] = glm::vec4(turned, static_cast<float>(offset));
    }
    return rows;
}

} // namespace storm::fx
