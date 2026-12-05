// The sea's mirror camera (renderer_bgfx/include/storm/render/mirror_camera.hpp): a ray of the view that meets the
// still water reaches it from the mirrored camera along its mirror image, and that direction must land in the mirror
// where the view shows the water, turned left for right (the mirror is drawn by a proper camera) and drawn in by the
// margin the mirror is widened by; the rays the waves bend stay in the mirror's frame up to that margin. For cameras
// high and low, looking down steeply and along the water, across the scene's usual widths. The water look reads the
// distance of what the mirror holds from its depth by the rows the mirror is drawn with (fs_port_sea2 seaMirrorTexel).
#include "storm/render/mirror_camera.hpp"

#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>

namespace
{
glm::vec2 Ndc(const glm::mat4 &clip, const glm::vec3 &direction)
{
    const glm::vec4 c = clip * glm::vec4(direction, 0.0f);
    return glm::vec2(c) / c.w;
}

glm::vec2 MirrorNdc(const storm::render::MirrorCamera &m, const glm::vec3 &direction)
{
    const glm::vec4 d(direction, 1.0f);
    const glm::vec4 c(glm::dot(m.rows[0], d), glm::dot(m.rows[1], d), glm::dot(m.rows[2], d), glm::dot(m.rows[3], d));
    REQUIRE(c.w > 0.0f);
    return glm::vec2(c) / c.w;
}
// The distance along `direction` from the mirrored camera of the point at `depth` (0..1), by the rows of the projection
// the mirror is drawn with, as fs_port_sea2's seaMirrorTexel finds it.
float DistanceAlong(const std::array<glm::vec4, 4> &rows, const glm::vec3 &direction, float depth)
{
    const glm::vec4 d(direction, 0.0f);
    return std::abs(rows[2].w - depth * rows[3].w) /
           std::max(std::abs(depth * glm::dot(rows[3], d) - glm::dot(rows[2], d)), 1.0e-6f);
}
} // namespace

TEST_CASE("a ray of the view meets the water where the mirror shows it")
{
    constexpr float kLevel = 0.8f;
    constexpr float kWiden = 0.17f;
    for (const float width : {1280.0f, 2400.0f})
        for (const float height : {1.7f, 6.0f, 40.0f})
            for (const float pitch : {-0.05f, -0.35f, -1.2f})
                for (const float yaw : {0.0f, 1.3f, -2.6f})
                {
                    const glm::vec3 camera(12.0f, kLevel + height, -30.0f);
                    const glm::vec3 forward(std::cos(pitch) * std::sin(yaw), std::sin(pitch),
                                            std::cos(pitch) * std::cos(yaw));
                    const glm::vec3 up = glm::normalize(glm::vec3(0, 1, 0) - forward * forward.y);
                    glm::mat4 view;
                    storm::math::viewMatrix(view, camera, camera + forward, up);
                    const glm::mat4 projection = storm::math::projectionMatrix(1.1f, width, 1000.0f, 0.1f, 4000.0f);
                    const storm::render::MirrorCamera m =
                        storm::render::MirrorOf(camera, forward, up, kLevel, projection, kWiden);
                    glm::mat4 rotation = view;
                    rotation[3] = glm::vec4(0, 0, 0, 1);
                    const glm::mat4 clip = projection * rotation;
                    const glm::mat4 inverse = glm::inverse(clip);
                    for (const float x : {-1.0f, -0.4f, 0.0f, 0.7f, 1.0f})
                        for (const float y : {-1.0f, -0.5f, 0.0f, 0.6f, 1.0f})
                        {
                            const glm::vec4 far = inverse * glm::vec4(x, y, 1.0f, 1.0f);
                            const glm::vec3 ray = glm::normalize(glm::vec3(far) / far.w);
                            if (ray.y >= -1e-3f)
                                continue; // above the horizon: no water there
                            const glm::vec3 water = camera + ray * ((kLevel - camera.y) / ray.y);
                            const glm::vec3 fromMirror = glm::normalize(water - m.eye);
                            const glm::vec2 seen = Ndc(clip, ray);
                            const glm::vec2 inMirror = MirrorNdc(m, fromMirror);
                            CAPTURE(width, height, pitch, yaw, x, y);
                            CHECK(inMirror.x == Approx(-seen.x * (1.0f - m.margin.x)).margin(1e-4));
                            CHECK(inMirror.y == Approx(seen.y * (1.0f - m.margin.y)).margin(1e-4));
                        }
                    // The view's half angles widened by kWiden each.
                    for (int axis = 0; axis < 2; ++axis)
                        CHECK(std::atan(1.0f / m.projection[axis][axis]) ==
                              Approx(std::atan(1.0f / projection[axis][axis]) + kWiden).margin(1e-5));
                }
}

TEST_CASE("the mirror's oblique near plane lies on the water")
{
    constexpr float kLevel = -0.3f;
    for (const float height : {1.7f, 15.0f})
        for (const float pitch : {-0.1f, -0.6f})
        {
            const glm::vec3 camera(5.0f, kLevel + height, 8.0f);
            const glm::vec3 forward(0.6f * std::cos(pitch), std::sin(pitch), 0.8f * std::cos(pitch));
            const glm::vec3 up = glm::normalize(glm::vec3(0, 1, 0) - forward * forward.y);
            const glm::mat4 projection = storm::math::projectionMatrix(1.1f, 1920.0f, 1080.0f, 0.1f, 4000.0f);
            const storm::render::MirrorCamera m =
                storm::render::MirrorOf(camera, forward, up, kLevel, projection, 0.17f);
            const glm::mat4 oblique = storm::render::WaterNear(m, m.projection, kLevel);
            // Points across the mirror's frame, near and far: above the water kept, under it clipped, on it at depth 0.
            const glm::mat4 toWorld = glm::inverse(m.view);
            int above = 0, under = 0;
            for (const float x : {-0.9f, 0.0f, 0.9f})
                for (const float y : {-0.9f, -0.3f, 0.3f, 0.9f})
                    for (const float distance : {2.0f, 30.0f, 800.0f})
                    {
                        const glm::vec4 inView(x * distance / m.projection[0][0], y * distance / m.projection[1][1],
                                               distance, 1.0f);
                        const glm::vec3 p(toWorld * inView);
                        const float height = p.y - kLevel;
                        const glm::vec4 plain = m.projection * inView;
                        const glm::vec4 clip = oblique * inView;
                        CAPTURE(x, y, distance, height, clip.z, clip.w);
                        // Only the depth changes: the picture is the mirror's.
                        CHECK(clip.x == Approx(plain.x).epsilon(1e-4));
                        CHECK(clip.y == Approx(plain.y).epsilon(1e-4));
                        CHECK(clip.w == Approx(plain.w).epsilon(1e-4));
                        const float depth = clip.z / clip.w;
                        if (std::abs(height) < 1e-2f)
                            continue;
                        if (height < 0.0f)
                        {
                            ++under;
                            CHECK(depth < 0.0f);
                        }
                        else
                        {
                            ++above;
                            CHECK((depth > 0.0f && depth < 1.0f));
                        }
                        // The point where the ray from the mirrored eye through it meets the water: depth 0.
                        const glm::vec3 eye(toWorld[3]);
                        const glm::vec3 water = eye + (p - eye) * ((kLevel - eye.y) / (p.y - eye.y));
                        const glm::vec4 onWater = oblique * m.view * glm::vec4(water, 1.0f);
                        if (onWater.w > 0.0f)
                            CHECK(onWater.z / onWater.w == Approx(0.0f).margin(1e-4));
                    }
            CHECK(above > 0);
            CHECK(under > 0);
        }
}

TEST_CASE("the mirror's depth gives back the distance of what it holds")
{
    constexpr float kLevel = 0.4f;
    for (const float height : {1.7f, 9.0f})
        for (const float pitch : {-0.08f, -0.5f})
        {
            const glm::vec3 camera(-7.0f, kLevel + height, 3.0f);
            const glm::vec3 forward(0.8f * std::cos(pitch), std::sin(pitch), -0.6f * std::cos(pitch));
            const glm::vec3 up = glm::normalize(glm::vec3(0, 1, 0) - forward * forward.y);
            const glm::mat4 projection = storm::math::projectionMatrix(1.1f, 2400.0f, 1080.0f, 0.1f, 4000.0f);
            const storm::render::MirrorCamera m =
                storm::render::MirrorOf(camera, forward, up, kLevel, projection, 0.17f);
            // The layers' mirror is drawn with the mirror's projection, the whole scene's with its near plane on the
            // water: the same picture (x, y, w), another depth.
            const glm::mat4 oblique = storm::render::WaterNear(m, m.projection, kLevel);
            const std::array<glm::vec4, 4> obliqueRows = storm::render::ClipRows(oblique, m.view);
            for (const int row : {0, 1, 3})
                for (int column = 0; column < 4; ++column)
                    CHECK(obliqueRows[row][column] == Approx(m.rows[row][column]).margin(1e-5));
            const glm::mat4 toWorld = glm::inverse(m.view);
            for (const float x : {-0.8f, 0.1f, 0.9f})
                for (const float y : {-0.9f, 0.0f, 0.7f})
                    for (const float distance : {3.0f, 40.0f, 900.0f})
                    {
                        const glm::vec4 inView(x * distance / m.projection[0][0], y * distance / m.projection[1][1],
                                               distance, 1.0f);
                        const glm::vec3 p(toWorld * inView);
                        const glm::vec3 direction = glm::normalize(p - m.eye);
                        const float along = glm::length(p - m.eye);
                        for (const auto &[projection, rows] :
                             {std::pair{m.projection, m.rows}, std::pair{oblique, obliqueRows}})
                        {
                            const glm::vec4 clip = projection * m.view * glm::vec4(p, 1.0f);
                            if (clip.z <= 0.0f)
                                continue; // under the water: the whole scene's mirror clips it
                            CAPTURE(height, pitch, x, y, distance, clip.z / clip.w);
                            // Single precision near the far plane (depth 0.9999) keeps about 0.2 %.
                            CHECK(DistanceAlong(rows, direction, clip.z / clip.w) == Approx(along).epsilon(3e-3));
                        }
                    }
        }
}
