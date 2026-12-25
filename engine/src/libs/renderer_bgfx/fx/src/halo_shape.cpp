#include "storm/fx/halo_shape.hpp"

#include <algorithm>
#include <cmath>

namespace storm::fx
{

std::optional<HaloSurface> MeasureHaloSurface(std::span<const HaloTriangle> triangles, const TexturePixels &emission)
{
    if (emission.Empty())
        return std::nullopt;
    // A darker texel does not shine: a map's black is rarely exactly 0.
    constexpr float kDark = 0.01f;
    const auto shines = [&](glm::vec2 uv) {
        const glm::vec2 at = (uv - glm::floor(uv)) * glm::vec2(float(emission.width), float(emission.height));
        const int x = std::min(int(at.x), emission.width - 1), y = std::min(int(at.y), emission.height - 1);
        const uint8_t *texel = &emission.srgb[size_t(y * emission.width + x) * 3];
        const float brightest = float(std::max({texel[0], texel[1], texel[2]})) / 255.0f;
        return brightest * brightest > kDark;
    };
    std::optional<HaloSurface> surface;
    // Every triangle is read at the middles of kSide^2 equal parts of it; a part that shines there counts whole.
    constexpr int kSide = 8;
    for (const HaloTriangle &t : triangles)
    {
        const auto part = [&](glm::vec2 a, glm::vec2 b, glm::vec2 c) {
            const glm::vec2 middle = (a + b + c) / (3.0f * kSide);
            if (!shines(t.uv[0] + middle.x * (t.uv[1] - t.uv[0]) + middle.y * (t.uv[2] - t.uv[0])))
                return;
            for (const glm::vec2 &corner : {a, b, c})
            {
                const glm::vec2 at = corner / float(kSide);
                const glm::vec3 p =
                    t.corners[0] + at.x * (t.corners[1] - t.corners[0]) + at.y * (t.corners[2] - t.corners[0]);
                if (!surface)
                    surface = HaloSurface{p, p};
                surface->lo = glm::min(surface->lo, p);
                surface->hi = glm::max(surface->hi, p);
            }
        };
        for (int i = 0; i < kSide; ++i)
            for (int j = 0; i + j < kSide; ++j)
            {
                const glm::vec2 a(i, j), b(i + 1, j), c(i, j + 1), d(i + 1, j + 1);
                part(a, b, c);
                if (i + j + 1 < kSide)
                    part(b, d, c);
            }
    }
    return surface;
}

std::optional<HaloRegion> SurfaceHaloRegion(const HaloSurface &surface, const std::array<float, 16> &clip, float size,
                                            const std::array<float, 2> &scale)
{
    constexpr float kNear = 0.1f; // nothing nearer is drawn
    const auto place = [&](const glm::vec3 &p) {
        glm::vec3 out; // clip x, y, w
        for (int c = 0; c < 3; ++c)
        {
            const int column = c < 2 ? c : 3;
            out[c] = p.x * clip[column] + p.y * clip[4 + column] + p.z * clip[8 + column] + clip[12 + column];
        }
        return out;
    };
    const float w = place((surface.lo + surface.hi) * 0.5f).z;
    if (w < kNear)
        return std::nullopt;
    HaloRegion region{glm::vec2(1e30f), glm::vec2(-1e30f), size / w * glm::vec2(scale[0], scale[1])};
    for (int corner = 0; corner < 8; ++corner)
    {
        const glm::vec3 at = place({corner & 1 ? surface.hi.x : surface.lo.x, corner & 2 ? surface.hi.y : surface.lo.y,
                                    corner & 4 ? surface.hi.z : surface.lo.z});
        const glm::vec2 seen = glm::vec2(at) / std::max(at.z, kNear);
        region.lo = glm::min(region.lo, seen);
        region.hi = glm::max(region.hi, seen);
    }
    // What is out of the picture gives no light to it: only what the camera sees is blurred.
    region.lo = glm::max(region.lo, glm::vec2(-1.0f));
    region.hi = glm::min(region.hi, glm::vec2(1.0f));
    if (region.lo.x >= region.hi.x || region.lo.y >= region.hi.y)
        return std::nullopt;
    region.lo -= kHaloDeviations * region.deviation;
    region.hi += kHaloDeviations * region.deviation;
    return region;
}

std::vector<glm::vec3> HaloPoints(std::span<const glm::vec3> lights, float apart)
{
    std::vector<glm::vec3> left(lights.begin(), lights.end()), points;
    while (!left.empty())
    {
        std::vector<glm::vec3> piece{left.back()};
        left.pop_back();
        for (size_t i = 0; i < piece.size(); ++i)
        {
            const glm::vec3 from = piece[i];
            const auto near = std::partition(left.begin(), left.end(),
                                             [&](const glm::vec3 &at) { return glm::distance(at, from) >= apart; });
            piece.insert(piece.end(), near, left.end());
            left.erase(near, left.end());
        }
        glm::vec3 sum{0.0f};
        for (const glm::vec3 &at : piece)
            sum += at;
        points.push_back(sum / float(piece.size()));
    }
    return points;
}

float HaloReach(const HaloShape &shape)
{
    return kHaloDeviations * std::sqrt(0.5f / shape.wide_rate);
}

HaloShape HaloAtLeast(const HaloShape &shape, float deviation)
{
    const float rate = 0.5f / (deviation * deviation);
    const float core = std::min(1.0f, rate / shape.core_rate), wide = std::min(1.0f, rate / shape.wide_rate);
    return {shape.core * core, shape.core_rate * core, shape.wide * wide, shape.wide_rate * wide};
}

HaloShape MakeHaloShape(float size)
{
    const float s2 = size * size;
    return {1.0f, 3.0f / s2, 0.16f, 0.5f / s2};
}

} // namespace storm::fx
