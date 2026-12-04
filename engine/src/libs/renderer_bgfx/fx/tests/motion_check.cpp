// The temporal anti-aliasing's jitter sequence and motion vectors (storm/fx/temporal.hpp,
// shaders/include/fx_motion.sh): a pixel drawn through the jittered fix-up and reprojected by fx::MotionMatrix lands
// where the surface point was in the previous frame, projected forward without the jitter, on OpenGL's and Vulkan's
// clip conventions; the jitter moves the picture by its pixels in texture coordinates; the sequence is the upscaler's
// Halton (2, 3).
#include "../../tests/check.hpp"
#include "storm/fx/temporal.hpp"

#include <storm_glm.h>
#include <glm/gtc/type_ptr.hpp>

#include <cmath>
#include <numbers>

namespace shader
{
using vec2 = glm::dvec2;
using vec4 = glm::dvec4;
using mat4 = glm::dmat4;
inline vec4 mul(const mat4 &m, const vec4 &v)
{
    return m * v;
}
#include "../shaders/include/fx_motion.sh"
} // namespace shader

namespace
{
using storm::fx::RowMatrix;

RowMatrix Translation(double x, double y, double z)
{
    return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1};
}

// About y, then moved: a D3D world or view matrix.
RowMatrix Placed(double yaw_degrees, double x, double y, double z)
{
    const double a = yaw_degrees * std::numbers::pi / 180.0, c = std::cos(a), s = std::sin(a);
    return {c, 0, -s, 0, 0, 1, 0, 0, s, 0, c, 0, x, y, z, 1};
}

RowMatrix Perspective(double fov_y_degrees, double aspect, double near_plane, double far_plane)
{
    const double ys = 1.0 / std::tan(fov_y_degrees * std::numbers::pi / 360.0), xs = ys / aspect;
    const double q = far_plane / (far_plane - near_plane);
    return {xs, 0, 0, 0, 0, ys, 0, 0, 0, 0, q, 1, 0, 0, -near_plane * q, 0};
}

// A point through row-vector matrices, D3D's order.
glm::dvec4 Through(glm::dvec4 p, std::initializer_list<const RowMatrix *> matrices)
{
    for (const RowMatrix *m : matrices)
    {
        glm::dvec4 r{};
        for (int c = 0; c < 4; ++c)
            r[c] = p.x * (*m)[c] + p.y * (*m)[4 + c] + p.z * (*m)[8 + c] + p.w * (*m)[12 + c];
        p = r;
    }
    return p;
}

// Texture coordinates of a backend clip position (fx_motion.sh's convention).
glm::dvec2 Uv(const glm::dvec4 &clip, double y_sign)
{
    return {clip.x / clip.w * 0.5 + 0.5, y_sign * clip.y / clip.w * 0.5 + 0.5};
}

void CheckJitterSequence()
{
    CHECK(storm::fx::JitterPhases(1280, 1920) == 18); // 8 x 1.5^2
    CHECK(storm::fx::JitterPhases(1920, 1920) == 8);
    const auto first = storm::fx::JitterPixels(0, 18), second = storm::fx::JitterPixels(1, 18);
    CHECK(first[0] == 0.0f && std::abs(first[1] + 1.0f / 6.0f) < 1e-6f);
    CHECK(second[0] == -0.25f && std::abs(second[1] - 1.0f / 6.0f) < 1e-6f);
    CHECK(storm::fx::JitterPixels(18, 18) == first); // a cycle of the phases
    double sum[2] = {0, 0};
    for (uint32_t i = 0; i < 18; ++i)
    {
        const auto j = storm::fx::JitterPixels(i, 18);
        CHECK(j[0] >= -0.5f && j[0] < 0.5f && j[1] >= -0.5f && j[1] < 0.5f);
        sum[0] += j[0], sum[1] += j[1];
    }
    CHECK(std::abs(sum[0] / 18) < 0.05 && std::abs(sum[1] / 18) < 0.05); // centred on the pixel
}

// A box seen by a camera; the camera and the box move between the frames.
void CheckMotion(bool flip_y, bool homogeneous_depth)
{
    constexpr double kWidth = 1280, kHeight = 720;
    const double y_sign = storm::fx::ClipYSign(flip_y);
    const RowMatrix proj = Perspective(60.0, kWidth / kHeight, 0.5, 3000.0);
    const RowMatrix view = Placed(2.0, -0.4, -2.0, 9.5), previous_view = Placed(0.0, 0.0, -2.0, 10.0);
    const std::array<float, 2> jitter = storm::fx::JitterPixels(5, storm::fx::JitterPhases(1280, 1920));
    const RowMatrix fix_jittered = storm::fx::ClipFixup(kWidth, kHeight, flip_y, homogeneous_depth, 0.0, jitter);
    const RowMatrix fix = storm::fx::ClipFixup(kWidth, kHeight, flip_y, homogeneous_depth, 0.0, {0.0f, 0.0f});
    const glm::dvec2 jitter_uv{jitter[0] / kWidth, jitter[1] / kHeight};

    struct Case
    {
        RowMatrix world, previous_world;
        glm::dvec4 point;
        double tolerance; // texture coordinates: 1e-5 is a hundredth of a pixel
    };
    const Case cases[] = {
        {Translation(3, 0, 20), Translation(3, 0, 20), {1, 1, -1, 1}, 1e-5},        // still, the camera moves
        {Placed(10, 3, 0, 20), Placed(8, 2.5, 0, 19.6), {1, 1, -1, 1}, 1e-5},       // the box moves too
        {Placed(10, 3, 0, 20), Placed(8, 2.5, 0, 19.6), {-2, 0.5, 2, 1}, 1e-5},     // another of its corners
        {Translation(40, 30, 1500), Translation(40, 30, 1500), {0, 0, 0, 1}, 1e-4}, // far: the depth's precision
    };
    for (const Case &c : cases)
    {
        const glm::dvec4 drawn = Through(c.point, {&c.world, &view, &proj, &fix_jittered});
        const glm::dvec4 still = Through(c.point, {&c.world, &view, &proj, &fix});
        const glm::dvec4 before = Through(c.point, {&c.previous_world, &previous_view, &proj, &fix});
        // The jitter moves the picture by its pixels, in texture coordinates' directions.
        const glm::dvec2 shake = Uv(drawn, y_sign) - Uv(still, y_sign);
        CHECK(std::abs(shake.x - jitter_uv.x) < 1e-9 && std::abs(shake.y - jitter_uv.y) < 1e-9);
        const auto motion =
            storm::fx::MotionMatrix(c.world, view, proj, fix_jittered, c.previous_world, previous_view, proj, fix);
        const glm::dvec2 got = shader::fxMotionUv(Uv(drawn, y_sign), drawn.z / drawn.w, y_sign, jitter_uv,
                                                  glm::dmat4(glm::make_mat4(motion.data())));
        const glm::dvec2 want = Uv(before, y_sign) - Uv(still, y_sign);
        if (!(std::abs(got.x - want.x) < c.tolerance && std::abs(got.y - want.y) < c.tolerance))
            std::printf("flip %d homogeneous %d: motion (%.7f, %.7f), want (%.7f, %.7f)\n", flip_y, homogeneous_depth,
                        got.x, got.y, want.x, want.y);
        CHECK(std::abs(got.x - want.x) < c.tolerance && std::abs(got.y - want.y) < c.tolerance);
    }
}
} // namespace

int main()
{
    CheckJitterSequence();
    CheckMotion(true, true);   // OpenGL
    CheckMotion(false, false); // Vulkan
    return failures != 0;
}
