#include "storm/fx/temporal.hpp"

#include <storm_glm.h>

#include <cmath>

namespace storm::fx
{

namespace
{
// The radical inverse of `index` in `base`.
float Halton(int32_t index, int32_t base)
{
    float f = 1.0f, result = 0.0f;
    for (int32_t i = index; i > 0; i /= base)
    {
        f /= static_cast<float>(base);
        result += f * static_cast<float>(i % base);
    }
    return result;
}

// The row-vector D3D matrix as glm's column-major one of the same products: (a * b) in D3D order is
// Glm(b) * Glm(a).
glm::dmat4 Glm(const RowMatrix &m)
{
    glm::dmat4 g;
    for (int row = 0; row < 4; ++row)
        for (int column = 0; column < 4; ++column)
            g[row][column] = m[row * 4 + column];
    return g;
}
} // namespace

int32_t JitterPhases(uint32_t render_width, uint32_t display_width)
{
    const float ratio = static_cast<float>(display_width) / static_cast<float>(render_width);
    return static_cast<int32_t>(8.0f * ratio * ratio);
}

std::array<float, 2> JitterPixels(uint32_t index, int32_t phases)
{
    const int32_t base = static_cast<int32_t>(index % static_cast<uint32_t>(phases)) + 1;
    return {Halton(base, 2) - 0.5f, Halton(base, 3) - 0.5f};
}

RowMatrix ClipFixup(double width, double height, bool flip_y, bool homogeneous_depth, double depth_bias,
                    std::array<float, 2> jitter)
{
    RowMatrix fix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const double fy = flip_y ? -1.0 : 1.0;
    fix[5] = fy;
    fix[12] = (1.0 + 2.0 * jitter[0]) / width;
    fix[13] = (-fy + 2.0 * ClipYSign(flip_y) * jitter[1]) / height;
    if (homogeneous_depth)
    {
        // D3D keeps z == 0 and z == w; after the remap to [-1, 1] rounding would clip them, so the range is shrunk by a
        // few depth-buffer steps.
        const double keep = 1.0 - 2e-6;
        fix[10] = 2.0 * keep;
        fix[14] = (-1.0 + 2.0 * depth_bias) * keep;
    }
    else
        fix[14] = depth_bias;
    return fix;
}

std::array<float, 16> MotionMatrix(const RowMatrix &world, const RowMatrix &view, const RowMatrix &proj,
                                   const RowMatrix &fix_jittered, const RowMatrix &previous_world,
                                   const RowMatrix &previous_view, const RowMatrix &previous_proj, const RowMatrix &fix)
{
    // D3D order: inverse(fix_jittered) * inverse(world * view * proj) * previous_world * previous_view *
    // previous_proj * fix; in glm's order the factors reverse. Doubles: the inverse of a far plane's depth is
    // ill-conditioned in floats.
    const glm::dmat4 current = Glm(proj) * Glm(view) * Glm(world);
    const glm::dmat4 previous = Glm(fix) * Glm(previous_proj) * Glm(previous_view) * Glm(previous_world);
    const glm::dmat4 motion = previous * glm::inverse(current) * glm::inverse(Glm(fix_jittered));
    std::array<float, 16> out{};
    for (int row = 0; row < 4; ++row)
        for (int column = 0; column < 4; ++column)
            out[row * 4 + column] = static_cast<float>(motion[row][column]);
    return out;
}

} // namespace storm::fx
