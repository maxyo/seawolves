// The camera of the sea's mirror (src/libs/sea README "Reflection"), shared by the sea and the renderer's mirror of the
// whole scene, without the renderer: host-checked by tests/sea_mirror_camera.
//
// The mirror is drawn from the camera mirrored in the still water, as the reflection cube is, so the sea's pixel
// program reads both along the same reflected ray. A mirror's basis is left-handed; the mirror is drawn by the proper
// camera at that point looking along the mirrored view with the mirrored up instead (the same rays, the picture
// turned over), so every draw keeps its winding. The program finds a ray in it by the rows below.
#pragma once

#include <storm_glm.h>

#include <array>
#include <cmath>

namespace storm::render
{
struct MirrorCamera
{
    glm::vec3 eye{};      // the camera mirrored in the still water
    glm::mat4 view{1.0f}; // world -> view (row-vector layout as the renderer's, glm column-vector product)
    glm::mat4 projection{1.0f};
    // ClipRows(projection, view): where a direction from `eye` lands in the mirror.
    std::array<glm::vec4, 4> rows{};
    // The share of the mirror's half width and half height beyond the view's own reflected rays (the margin for the
    // waves' tilt): the program fades the mirror out over it.
    glm::vec2 margin{};
};

// Rows of `projection` times `view` without its translation: a point d metres from the camera (view's axes, world
// units) lands at clip (dot(rows[0], (d, 1)), dot(rows[1], (d, 1)), .., dot(rows[3], (d, 1))); a direction lands where
// any point along it does in x, y and w, and rows[2] with rows[3] give the depth (0..1) of the point a distance along
// it.
inline std::array<glm::vec4, 4> ClipRows(const glm::mat4 &projection, const glm::mat4 &view)
{
    glm::mat4 rotation = view;
    rotation[3] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    const glm::mat4 toClip = projection * rotation;
    std::array<glm::vec4, 4> rows;
    for (int row = 0; row < 4; ++row)
        rows[row] = glm::vec4(toClip[0][row], toClip[1][row], toClip[2][row], toClip[3][row]);
    return rows;
}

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
    m.rows = ClipRows(m.projection, m.view);
    return m;
}

// `projection` with its near plane on `world_plane` (Lengyel 2005, "Oblique View Frustum Depth Projection and
// Clipping"): a draw that is not clipped otherwise loses everything on the plane's negative side, where the eye of
// `view` must lie. The renderer's conventions: row vectors as stored (glm column-vector product), depth 0..1.
inline glm::mat4 ObliqueNear(const glm::mat4 &view, const glm::mat4 &projection, const glm::vec4 &world_plane)
{
    const glm::vec4 plane = world_plane * glm::inverse(view); // in the view's space
    // The view-space corner of the far plane opposite the plane, which keeps its depth 1.
    const glm::vec4 corner((std::copysign(1.0f, plane.x) - projection[2][0]) / projection[0][0],
                           (std::copysign(1.0f, plane.y) - projection[2][1]) / projection[1][1], 1.0f,
                           (1.0f - projection[2][2]) / projection[3][2]);
    const glm::vec4 depth = plane / glm::dot(plane, corner);
    glm::mat4 oblique = projection;
    for (int row = 0; row < 4; ++row)
        oblique[row][2] = depth[row];
    return oblique;
}

// `projection` with its near plane on the still water at `level`: nothing under the water is drawn. The mirrored eye
// lies under it.
inline glm::mat4 WaterNear(const MirrorCamera &m, const glm::mat4 &projection, float level)
{
    return ObliqueNear(m.view, projection, glm::vec4(0.0f, 1.0f, 0.0f, -level));
}
} // namespace storm::render
