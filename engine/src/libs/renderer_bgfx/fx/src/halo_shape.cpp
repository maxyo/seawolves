#include "storm/fx/halo_shape.hpp"

#include <algorithm>
#include <cmath>
#include <map>

#include <glm/gtc/constants.hpp>

namespace storm::fx
{

std::vector<HaloEmitter> MeasureHaloEmitters(std::span<const HaloTriangle> triangles, const TexturePixels &emission,
                                             float strength, float apart)
{
    if (emission.Empty() || !(apart > 0.0f))
        return {};
    // A darker texel does not shine: a map's black is rarely exactly 0, and would join the pieces into one.
    constexpr float kDark = 0.01f;
    const auto light = [&](glm::vec2 uv) {
        const glm::vec2 at = (uv - glm::floor(uv)) * glm::vec2(float(emission.width), float(emission.height));
        const int x = std::min(int(at.x), emission.width - 1), y = std::min(int(at.y), emission.height - 1);
        const uint8_t *texel = &emission.srgb[size_t(y * emission.width + x) * 3];
        const float brightest = float(std::max({texel[0], texel[1], texel[2]})) / 255.0f;
        return brightest * brightest > kDark ? brightest * brightest * strength : 0.0f;
    };
    struct Sums
    {
        double area = 0.0;
        glm::dvec3 sum{0.0}, squares{0.0};
    };
    // The light by cells of half that distance; lit cells that touch are one piece.
    std::map<std::array<int, 3>, Sums> cells;
    const float cell = apart / 2.0f;
    // Every triangle is read at the middles of kSide^2 equal parts of it.
    constexpr int kSide = 8;
    for (const HaloTriangle &t : triangles)
    {
        const glm::vec3 &a = t.corners[0];
        const glm::vec3 u = t.corners[1] - a, v = t.corners[2] - a;
        const double part = 0.5 * double(glm::length(glm::cross(u, v))) / double(kSide * kSide);
        const auto add = [&](float s, float r) {
            const double e = part * double(light(t.uv[0] + s * (t.uv[1] - t.uv[0]) + r * (t.uv[2] - t.uv[0])));
            if (!(e > 0.0))
                return;
            const glm::dvec3 p(a + s * u + r * v);
            const glm::ivec3 at(glm::floor(p / double(cell)));
            Sums &c = cells[{at.x, at.y, at.z}];
            c.area += e;
            c.sum += e * p;
            c.squares += e * p * p;
        };
        for (int i = 0; i < kSide; ++i)
            for (int j = 0; i + j < kSide; ++j)
            {
                add((float(i) + 1.0f / 3.0f) / kSide, (float(j) + 1.0f / 3.0f) / kSide);
                if (i + j + 1 < kSide)
                    add((float(i) + 2.0f / 3.0f) / kSide, (float(j) + 2.0f / 3.0f) / kSide);
            }
    }
    std::vector<HaloEmitter> emitters;
    while (!cells.empty())
    {
        Sums piece;
        std::vector<std::array<int, 3>> open{cells.begin()->first};
        while (!open.empty())
        {
            const std::array<int, 3> at = open.back();
            open.pop_back();
            const auto found = cells.find(at);
            if (found == cells.end())
                continue;
            piece.area += found->second.area;
            piece.sum += found->second.sum;
            piece.squares += found->second.squares;
            cells.erase(found);
            for (int x = -1; x <= 1; ++x)
                for (int y = -1; y <= 1; ++y)
                    for (int z = -1; z <= 1; ++z)
                        open.push_back({at[0] + x, at[1] + y, at[2] + z});
        }
        const glm::dvec3 middle = piece.sum / piece.area, variance = piece.squares / piece.area - middle * middle;
        emitters.push_back(
            {glm::vec3(middle), float(piece.area), float(std::max((variance.x + variance.y + variance.z) / 3.0, 0.0))});
    }
    return emitters;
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
    return 3.5f * std::sqrt(0.5f / shape.wide_rate); // deviations: that lobe is 1/457 of its middle
}

HaloShape HaloAtLeast(const HaloShape &shape, float deviation)
{
    const float rate = 0.5f / (deviation * deviation);
    const float core = std::min(1.0f, rate / shape.core_rate), wide = std::min(1.0f, rate / shape.wide_rate);
    return {shape.core * core, shape.core_rate * core, shape.wide * wide, shape.wide_rate * wide};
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
