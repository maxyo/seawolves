// The sea's mirror camera (src/libs/sea/src/mirror_camera.hpp): a ray of the view that meets the still water reaches
// it from the mirrored camera along its mirror image, and that direction must land in the mirror where the view shows
// the water, turned left for right (the mirror is drawn by a proper camera) and drawn in by the margin the mirror is
// widened by; the rays the waves bend stay in the mirror's frame up to that margin. For cameras high and low, looking
// down steeply and along the water, across the scene's usual widths.
#include "../../src/libs/sea/src/mirror_camera.hpp"

#include <catch2/catch.hpp>

#include <cmath>

namespace
{
glm::vec2 Ndc(const glm::mat4 &clip, const glm::vec3 &direction)
{
    const glm::vec4 c = clip * glm::vec4(direction, 0.0f);
    return glm::vec2(c) / c.w;
}

glm::vec2 MirrorNdc(const storm::sea::MirrorCamera &m, const glm::vec3 &direction)
{
    const glm::vec4 d(direction, 1.0f);
    const glm::vec4 c(glm::dot(m.rows[0], d), glm::dot(m.rows[1], d), glm::dot(m.rows[2], d), glm::dot(m.rows[3], d));
    REQUIRE(c.w > 0.0f);
    return glm::vec2(c) / c.w;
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
                    const storm::sea::MirrorCamera m =
                        storm::sea::MirrorOf(camera, forward, up, kLevel, projection, kWiden);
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
