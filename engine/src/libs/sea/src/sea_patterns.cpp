#include "sea_patterns.hpp"

#include "parallel_for.hpp"
#include "storm_glm.h"

#include <glm/gtc/noise.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>

namespace storm::sea
{
namespace
{
// Worley's cellular noise ("A cellular texture basis function", SIGGRAPH 1996) tiled over `n` x `n` cells: one feature
// point a cell, the same on every run (a fixed seed).
class Cells
{
  public:
    Cells(int n, uint32_t seed) : n_(n), points_(static_cast<size_t>(n) * n)
    {
        std::mt19937 random(seed);
        std::uniform_real_distribution<float> place(0.1f, 0.9f);
        for (glm::vec2 &point : points_)
            point = {place(random), place(random)};
    }

    // The distances (in cells) from `p` (in cells) to the nearest and the second nearest feature point.
    glm::vec2 Nearest(glm::vec2 p) const
    {
        const int cx = static_cast<int>(std::floor(p.x)), cy = static_cast<int>(std::floor(p.y));
        float first = 1.0e9f, second = 1.0e9f;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++)
            {
                const int x = cx + dx, y = cy + dy;
                const int wx = ((x % n_) + n_) % n_, wy = ((y % n_) + n_) % n_;
                const float d = glm::distance(p, glm::vec2(x, y) + points_[static_cast<size_t>(wy) * n_ + wx]);
                if (d < first)
                {
                    second = first;
                    first = d;
                }
                else if (d < second)
                    second = d;
            }
        return {first, second};
    }

    // 1 on the borders between cells (where the two nearest points are equally far), 0 beyond `width` cells of them.
    float Border(glm::vec2 uv, glm::vec2 warp, float width) const
    {
        const glm::vec2 d = Nearest(uv * static_cast<float>(n_) + warp);
        return 1.0f - glm::smoothstep(0.0f, width, d.y - d.x);
    }

  private:
    int n_;
    std::vector<glm::vec2> points_;
};

// Perlin noise summed over `octaves` octaves, repeating once over the tile (GLM's periodic noise), about -1..1.
float Fbm(glm::vec2 uv, float frequency, int octaves, float shift)
{
    float sum = 0.0f, weight = 1.0f, total = 0.0f;
    for (int i = 0; i < octaves; i++)
    {
        sum += weight * glm::perlin(uv * frequency + shift, glm::vec2(frequency));
        total += weight;
        weight *= 0.5f;
        frequency *= 2.0f;
    }
    return sum / total * 1.4f;
}

// A slow push of the cells, repeating over the tile: the borders wander instead of running straight.
glm::vec2 Warp(glm::vec2 uv, float frequency, float amount)
{
    return amount * glm::vec2(Fbm(uv, frequency, 3, 0.0f), Fbm(uv, frequency, 3, 17.3f));
}

float Value(SeaPattern kind, glm::vec2 uv)
{
    switch (kind)
    {
    case SeaPattern::Foam: {
        // Rims of bubbles of two sizes over a fine froth, gathered into broad patches.
        static const Cells large(10, 11), small(24, 12);
        const float rims = std::max(0.9f * large.Border(uv, Warp(uv, 4.0f, 0.5f), 0.3f),
                                    0.8f * small.Border(uv, Warp(uv, 8.0f, 0.4f), 0.35f));
        const float froth = glm::smoothstep(-0.2f, 0.6f, Fbm(uv, 16.0f, 3, 2.3f));
        const float patches = glm::smoothstep(-0.35f, 0.45f, Fbm(uv, 4.0f, 4, 5.1f));
        return std::max(rims, 0.75f * froth) * (0.35f + 0.65f * patches);
    }
    case SeaPattern::Lace: {
        static const Cells coarse(7, 21), fine(16, 22);
        const float strands = coarse.Border(uv, Warp(uv, 3.0f, 0.7f), 0.09f);
        const float threads = fine.Border(uv, Warp(uv, 6.0f, 0.5f), 0.07f);
        const float holes = glm::smoothstep(-0.25f, 0.35f, Fbm(uv, 2.0f, 3, 9.7f));
        return std::max(strands, 0.6f * threads) * (0.4f + 0.6f * holes);
    }
    case SeaPattern::Caustics: {
        // Thin lines that fade off to either side, brighter in some stretches than others: about a twentieth of the
        // tile lit on average, the lines' cores rarely above half.
        static const Cells net(12, 31);
        const glm::vec2 d = net.Nearest(uv * 12.0f + Warp(uv, 4.0f, 0.5f));
        const float line = std::exp(-(d.y - d.x) / 0.045f);
        const float glow = glm::smoothstep(-0.5f, 0.6f, Fbm(uv, 5.0f, 3, 4.1f));
        return line * (0.2f + 0.6f * glow);
    }
    }
    throw std::invalid_argument("sea: no such pattern");
}

std::vector<std::vector<uint8_t>> Draw(SeaPattern kind, int size)
{
    std::vector<float> level(static_cast<size_t>(size) * size);
    ParallelFor().run(static_cast<size_t>(size), [&](size_t y) {
        for (int x = 0; x < size; x++)
            level[y * size + x] =
                std::clamp(Value(kind, (glm::vec2(x, y) + 0.5f) / static_cast<float>(size)), 0.0f, 1.0f);
    });
    std::vector<std::vector<uint8_t>> levels;
    for (int side = size;; side /= 2)
    {
        std::vector<uint8_t> &bytes = levels.emplace_back(level.size());
        std::ranges::transform(level, bytes.begin(),
                               [](float v) { return static_cast<uint8_t>(std::lround(v * 255.0f)); });
        if (side == 1)
            return levels;
        const int half = side / 2;
        std::vector<float> next(static_cast<size_t>(half) * half);
        for (int y = 0; y < half; y++)
            for (int x = 0; x < half; x++)
            {
                const auto at = [&](int i, int j) { return level[static_cast<size_t>(2 * y + j) * side + 2 * x + i]; };
                next[static_cast<size_t>(y) * half + x] = 0.25f * (at(0, 0) + at(1, 0) + at(0, 1) + at(1, 1));
            }
        level = std::move(next);
    }
}
} // namespace

const std::vector<std::vector<uint8_t>> &MakeSeaPattern(SeaPattern kind, int size)
{
    if (size < 8 || (size & (size - 1)) != 0)
        throw std::invalid_argument("sea: no pattern of " + std::to_string(size) + " texels");
    static std::map<std::pair<SeaPattern, int>, std::vector<std::vector<uint8_t>>> made;
    std::vector<std::vector<uint8_t>> &levels = made[{kind, size}];
    if (levels.empty())
        levels = Draw(kind, size);
    return levels;
}
} // namespace storm::sea
