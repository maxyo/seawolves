#include "storm/fx/halo_shape.hpp"

#include <algorithm>
#include <cmath>

#include <glm/gtc/constants.hpp>

namespace storm::fx
{

HaloEmitter MeasureHaloEmitter(std::span<const HaloTriangle> triangles, const TexturePixels &emission, float strength)
{
    if (emission.Empty())
        return {};
    const auto light = [&](glm::vec2 uv) {
        const glm::vec2 at = (uv - glm::floor(uv)) * glm::vec2(float(emission.width), float(emission.height));
        const int x = std::min(int(at.x), emission.width - 1), y = std::min(int(at.y), emission.height - 1);
        const uint8_t *texel = &emission.srgb[size_t(y * emission.width + x) * 3];
        const float brightest = float(std::max({texel[0], texel[1], texel[2]})) / 255.0f;
        return brightest * brightest * strength;
    };
    // Every triangle is read at the middles of kSide^2 equal parts of it.
    constexpr int kSide = 8;
    double area = 0.0;
    glm::dvec3 sum(0.0), squares(0.0);
    for (const HaloTriangle &t : triangles)
    {
        const glm::vec3 &a = t.corners[0];
        const glm::vec3 u = t.corners[1] - a, v = t.corners[2] - a;
        const double part = 0.5 * double(glm::length(glm::cross(u, v))) / double(kSide * kSide);
        const auto add = [&](float s, float r) {
            const double e = part * double(light(t.uv[0] + s * (t.uv[1] - t.uv[0]) + r * (t.uv[2] - t.uv[0])));
            const glm::dvec3 p(a + s * u + r * v);
            area += e;
            sum += e * p;
            squares += e * p * p;
        };
        for (int i = 0; i < kSide; ++i)
            for (int j = 0; i + j < kSide; ++j)
            {
                add((float(i) + 1.0f / 3.0f) / kSide, (float(j) + 1.0f / 3.0f) / kSide);
                if (i + j + 1 < kSide)
                    add((float(i) + 2.0f / 3.0f) / kSide, (float(j) + 2.0f / 3.0f) / kSide);
            }
    }
    if (!(area > 0.0))
        return {};
    const glm::dvec3 middle = sum / area, variance = squares / area - middle * middle;
    return {float(area), float(std::max((variance.x + variance.y + variance.z) / 3.0, 0.0))};
}

HaloShape MakeHaloShape(float size, const std::optional<HaloEmitter> &emitter)
{
    const float s2 = size * size;
    if (!emitter)
        return {1.0f, 3.0f / s2, 0.16f, 0.5f / s2};
    // The shining surface as the camera sees it, on average over the directions a quarter of its area, blurred: 0.85 of
    // it by a Gaussian of 0.35 sizes and 0.22 by one of a size, each widened by the surface's own spread.
    const float seen = emitter->area / 4.0f;
    const auto lobe = [&](float share, float deviation) {
        const float variance = deviation * deviation * s2 + emitter->variance;
        return std::pair{share * seen / (glm::two_pi<float>() * variance), 0.5f / variance};
    };
    const auto [core, core_rate] = lobe(0.85f, 0.35f);
    const auto [wide, wide_rate] = lobe(0.22f, 1.0f);
    return {core, core_rate, wide, wide_rate};
}

} // namespace storm::fx
