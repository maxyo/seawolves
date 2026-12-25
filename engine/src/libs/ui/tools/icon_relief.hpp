// The relief of the one-colour icons (icon_bake.cpp): an icon is layers, back to front, each a silhouette with the
// lines cut into it. A layer is a sheet of metal chased along its edges: its height grows from the edge inwards over
// the width of its bevel, and one light from the upper left makes the lit side bright and the far side dark, so a
// blade gets its ridge and a coin its rim from the silhouette alone. A layer keeps a clear line around itself on the
// layers under it. Everything is said in how much of the icon's colour shows and how much it covers, so one icon is
// brass on wood and a print in ink on parchment.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace relief
{

constexpr int kSide = 512;              // the canvas the relief is computed on, scaled down to each level
constexpr float kUnits = 48.0f / kSide; // icon units (the 48 x 48 box) per canvas pixel

struct Layer
{
    // Coverage, kSide x kSide: the silhouette; the lines that part the metal (each side gets its own bevel); the lines
    // engraved in its surface (the relief runs on under them: the staves of a barrel, the meridians of a globe).
    std::vector<float> fill, cut, engraved;
    float bevel = 3.0f; // units from the edge to the full height
    float tone = 0.8f;  // how bright its flat top is: a layer further back can be darker
};

// Distance in units from every pixel to the nearest one with `inside` == `to` (Felzenszwalb, Huttenlocher: the exact
// Euclidean transform as two passes of lower envelopes of parabolas).
inline std::vector<float> Distance(const std::vector<bool> &inside, bool to)
{
    constexpr float kFar = 1e9f;
    std::vector<float> field(inside.size());
    for (size_t i = 0; i < field.size(); ++i)
        field[i] = inside[i] == to ? 0.0f : kFar;
    std::vector<float> from(kSide), edge(kSide + 1);
    std::vector<int> at(kSide);
    const auto line = [&](size_t first, size_t step) {
        for (int i = 0; i < kSide; ++i)
            from[i] = field[first + i * step];
        int last = 0;
        at[0] = 0, edge[0] = -kFar, edge[1] = kFar;
        for (int q = 1; q < kSide; ++q)
        {
            float cross;
            for (;;)
            {
                const int p = at[last];
                cross = ((from[q] + float(q) * q) - (from[p] + float(p) * p)) / float(2 * (q - p));
                if (cross > edge[last] || last == 0)
                    break;
                --last;
            }
            if (cross > edge[last])
                ++last;
            at[last] = q, edge[last] = last == 0 ? -kFar : cross, edge[last + 1] = kFar;
        }
        for (int q = 0, k = 0; q < kSide; ++q)
        {
            while (edge[k + 1] < q)
                ++k;
            field[first + q * step] = float(q - at[k]) * (q - at[k]) + from[at[k]];
        }
    };
    for (int x = 0; x < kSide; ++x)
        line(x, kSide);
    for (int y = 0; y < kSide; ++y)
        line(static_cast<size_t>(y) * kSide, 1);
    for (float &d : field)
        d = std::sqrt(d) * kUnits;
    return field;
}

// Three box passes, close to a Gaussian: the facets meet in soft ridges, without the steps of a pixel edge.
inline void Soften(std::vector<float> &field, int radius)
{
    std::vector<float> other(field.size());
    for (int pass = 0; pass < 6; ++pass)
    {
        const bool down = pass % 2 == 1;
        for (int line = 0; line < kSide; ++line)
        {
            const auto at = [&](int i) -> float & {
                i = std::clamp(i, 0, kSide - 1);
                return field[down ? static_cast<size_t>(i) * kSide + line : static_cast<size_t>(line) * kSide + i];
            };
            float sum = 0.0f;
            for (int i = -radius; i <= radius; ++i)
                sum += at(i);
            for (int i = 0; i < kSide; ++i)
            {
                other[down ? static_cast<size_t>(i) * kSide + line : static_cast<size_t>(line) * kSide + i] =
                    sum / float(2 * radius + 1);
                sum += at(i + radius + 1) - at(i - radius);
            }
        }
        field.swap(other);
    }
}

// How much of the colour a layer shows at every pixel (0 to 1).
inline std::vector<float> Lit(const Layer &layer)
{
    std::vector<bool> solid(layer.fill.size());
    for (size_t i = 0; i < solid.size(); ++i)
        solid[i] = layer.fill[i] > 0.5f && layer.cut[i] < 0.5f;
    std::vector<float> height = Distance(solid, false);
    for (float &h : height)
    {
        const float t = std::min(h / layer.bevel, 1.0f);
        h = layer.bevel * (1.5f * t - 0.5f * t * t * t) * 0.62f; // steep at the edge, level at the top
    }
    Soften(height, 3);
    constexpr float kLight[3] = {-0.50f, -0.66f, 0.56f};
    std::vector<float> tone(height.size());
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x)
        {
            const auto h = [&](int ax, int ay) {
                return height[static_cast<size_t>(std::clamp(ay, 0, kSide - 1)) * kSide + std::clamp(ax, 0, kSide - 1)];
            };
            const float dx = (h(x + 1, y) - h(x - 1, y)) / (2.0f * kUnits);
            const float dy = (h(x, y + 1) - h(x, y - 1)) / (2.0f * kUnits);
            const float facing =
                (-dx * kLight[0] - dy * kLight[1] + kLight[2]) / std::sqrt(dx * dx + dy * dy + 1.0f) - kLight[2];
            const float flat = std::min(layer.tone + 0.08f, 1.0f) * (1.04f - 0.10f * float(y) / kSide);
            tone[static_cast<size_t>(y) * kSide + x] =
                std::clamp(facing > 0.0f ? flat + (1.0f - flat) * std::min(facing / 0.36f, 1.0f)
                                         : flat * (1.0f + std::max(facing / 1.05f, -0.62f)),
                           0.0f, 1.0f);
        }
    return tone;
}

// The icon at `px` (kSide is a multiple of it): (colour, coverage) pairs of 0 to 255, the colour premultiplied.
class Icon
{
  public:
    explicit Icon(std::vector<Layer> layers) : layers_(std::move(layers))
    {
        for (const Layer &layer : layers_)
        {
            lit_.push_back(Lit(layer));
            std::vector<bool> solid(layer.fill.size());
            for (size_t i = 0; i < solid.size(); ++i)
                solid[i] = layer.fill[i] > 0.5f;
            away_.push_back(Distance(solid, true));
        }
    }

    std::vector<unsigned char> At(int px) const
    {
        // The clear line around a layer: never thinner than most of a pixel, or it is lost in a small icon.
        const float gap = std::clamp(0.9f * 48.0f / float(px), 1.2f, 1.8f);
        constexpr float kCutCover = 0.25f, kCutTone = 0.3f; // a cut is dark on wood and still a line on parchment
        std::vector<float> colour(static_cast<size_t>(kSide) * kSide, 0.0f), cover(colour.size(), 0.0f);
        for (size_t n = 0; n < layers_.size(); ++n)
            for (size_t i = 0; i < colour.size(); ++i)
            {
                const float clear = std::clamp((gap - away_[n][i]) / kUnits + 0.5f, 0.0f, 1.0f);
                const float under = 1.0f - clear;
                const float a = layers_[n].fill[i], c = std::max(layers_[n].cut[i], layers_[n].engraved[i]);
                const float own = a * (1.0f - c * (1.0f - kCutCover));
                const float tone = lit_[n][i] * (1.0f - c) + kCutTone * c;
                colour[i] = colour[i] * under * (1.0f - own) + tone * own;
                cover[i] = cover[i] * under * (1.0f - own) + own;
            }
        const int step = kSide / px;
        std::vector<unsigned char> out(static_cast<size_t>(px) * px * 2);
        for (int y = 0; y < px; ++y)
            for (int x = 0; x < px; ++x)
            {
                float t = 0.0f, g = 0.0f;
                for (int v = 0; v < step; ++v)
                    for (int u = 0; u < step; ++u)
                    {
                        const size_t i = static_cast<size_t>(y * step + v) * kSide + x * step + u;
                        t += colour[i], g += cover[i];
                    }
                const float scale = 255.0f / float(step * step);
                out[(static_cast<size_t>(y) * px + x) * 2] = static_cast<unsigned char>(std::lround(t * scale));
                out[(static_cast<size_t>(y) * px + x) * 2 + 1] = static_cast<unsigned char>(std::lround(g * scale));
            }
        return out;
    }

  private:
    std::vector<Layer> layers_;
    std::vector<std::vector<float>> lit_, away_;
};

} // namespace relief
