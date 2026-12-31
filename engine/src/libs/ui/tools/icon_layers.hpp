// The one-colour icons (icon_bake.cpp): an icon is flat layers, back to front, each a silhouette of one tone with the
// lines cut into it. A layer keeps a clear line around itself on the layers under it. Everything is said in how much of
// the icon's colour shows and how much it covers, so one icon is light on wood and a print in ink on parchment.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace icon_layers
{

constexpr int kSide = 512;              // the canvas an icon is put together on, scaled down to each level
constexpr float kUnits = 48.0f / kSide; // icon units (the 48 x 48 box) per canvas pixel

struct Layer
{
    std::vector<float> fill, cut; // coverage, kSide x kSide: the silhouette; the lines cut into it
    float tone = 1.0f;            // how much of the colour it shows: a layer further back can be darker
};

// Distance in units from every pixel to the nearest one that is `inside` (Felzenszwalb, Huttenlocher: the exact
// Euclidean transform as two passes of lower envelopes of parabolas).
inline std::vector<float> Distance(const std::vector<bool> &inside)
{
    constexpr float kFar = 1e9f;
    std::vector<float> field(inside.size());
    for (size_t i = 0; i < field.size(); ++i)
        field[i] = inside[i] ? 0.0f : kFar;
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

// How much of the colour a layer shows on canvas row `y` (0 to 1): its tone, a little less towards the icon's foot.
inline float Shown(const Layer &layer, int y)
{
    return std::min(layer.tone * (1.04f - 0.10f * float(y) / kSide), 1.0f);
}

// The icon at `px` (kSide is a multiple of it): (colour, coverage) pairs of 0 to 255, the colour premultiplied.
class Icon
{
  public:
    explicit Icon(std::vector<Layer> layers) : layers_(std::move(layers))
    {
        for (const Layer &layer : layers_)
        {
            std::vector<bool> solid(layer.fill.size());
            for (size_t i = 0; i < solid.size(); ++i)
                solid[i] = layer.fill[i] > 0.5f;
            away_.push_back(Distance(solid));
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
                const float a = layers_[n].fill[i], c = layers_[n].cut[i];
                const float own = a * (1.0f - c * (1.0f - kCutCover));
                const float tone = Shown(layers_[n], static_cast<int>(i / kSide)) * (1.0f - c) + kCutTone * c;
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
    std::vector<std::vector<float>> away_;
};

} // namespace icon_layers
