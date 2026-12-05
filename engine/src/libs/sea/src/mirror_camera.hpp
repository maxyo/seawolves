// The camera of the sea's mirror (README "Reflection"), without the renderer: host-checked by tests/sea_mirror_camera.
//
// The mirror is drawn from the camera mirrored in the still water, as the reflection cube is, so the sea's pixel
// program reads both along the same reflected ray. A mirror's basis is left-handed; the mirror is drawn by the proper
// camera at that point looking along the mirrored view with the mirrored up instead (the same rays, the picture
// turned over), so every draw keeps its winding. The program finds a ray in it by the rows below.
#pragma once

#include <storm_glm.h>

#include <array>
#include <cmath>

namespace storm::sea
{
struct MirrorCamera
{
    glm::vec3 eye{};      // the camera mirrored in the still water
    glm::mat4 view{1.0f}; // world -> view (row-vector layout as the renderer's, glm column-vector product)
    glm::mat4 projection{1.0f};
    // Rows of `projection` times `view` without its translation: a direction d from `eye` lands at clip
    // (dot(rows[0], (d, 1)), dot(rows[1], (d, 1)), .., dot(rows[3], (d, 1))).
    std::array<glm::vec4, 4> rows{};
    // The share of the mirror's half width and half height beyond the view's own reflected rays (the margin for the
    // waves' tilt): the program fades the mirror out over it.
    glm::vec2 margin{};
};

// `camera` the camera's position; `forward`, `up` its axes (world, unit length); `level` the still water's height;
// `projection` the camera's (a perspective without skew); `widen` radians added to each half angle of the view for
// the rays the waves bend out of it.
inline MirrorCamera MirrorOf(const glm::vec3 &camera, const glm::vec3 &forward, const glm::vec3 &up, float level,
                             const glm::mat4 &projection, float widen)
{
    MirrorCamera m;
    m.eye = glm::vec3(camera.x, 2.0f * level - camera.y, camera.z);
    const glm::vec3 mirroredForward(forward.x, -forward.y, forward.z);
    const glm::vec3 mirroredUp(up.x, -up.y, up.z);
    storm::math::viewMatrix(m.view, m.eye, m.eye + mirroredForward, mirroredUp);
    m.projection = projection;
    for (int axis = 0; axis < 2; ++axis)
    {
        const float half = 1.0f / projection[axis][axis]; // the tangent of the view's half angle
        const float wide = std::tan(std::atan(half) + widen);
        m.projection[axis][axis] = 1.0f / wide;
        m.margin[axis] = 1.0f - half / wide;
    }
    glm::mat4 rotation = m.view;
    rotation[3] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    const glm::mat4 toClip = m.projection * rotation;
    for (int row = 0; row < 4; ++row)
        m.rows[row] = glm::vec4(toClip[0][row], toClip[1][row], toClip[2][row], toClip[3][row]);
    return m;
}
} // namespace storm::sea
