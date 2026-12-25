#include "mips.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace storm::texture
{
namespace
{
// sRGB <-> linear. To sRGB through a table over linear values: kToSrgbSize steps keep the darkest 8-bit sRGB steps
// (where the curve is steepest, 12.92) apart.
constexpr int kToSrgbSize = 16384;

const std::array<float, 256> &to_linear_table()
{
    static const std::array<float, 256> table = [] {
        std::array<float, 256> t{};
        for (int i = 0; i < 256; ++i)
        {
            const float c = i / 255.0f;
            t[i] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        }
        return t;
    }();
    return table;
}

const std::vector<uint8_t> &to_srgb_table()
{
    static const std::vector<uint8_t> table = [] {
        std::vector<uint8_t> t(kToSrgbSize + 1);
        for (int i = 0; i <= kToSrgbSize; ++i)
        {
            const float l = float(i) / kToSrgbSize;
            const float c = l <= 0.0031308f ? l * 12.92f : 1.055f * std::pow(l, 1.0f / 2.4f) - 0.055f;
            t[i] = uint8_t(std::clamp(c * 255.0f + 0.5f, 0.0f, 255.0f));
        }
        return t;
    }();
    return table;
}

const std::array<float, 256> &to_unit_table()
{
    static const std::array<float, 256> table = [] {
        std::array<float, 256> t{};
        for (int i = 0; i < 256; ++i)
            t[i] = i / 255.0f;
        return t;
    }();
    return table;
}

uint8_t to_srgb(const uint8_t *table, float linear)
{
    return table[size_t(std::clamp(linear, 0.0f, 1.0f) * kToSrgbSize + 0.5f)];
}

uint8_t to_unit(float value)
{
    return uint8_t(std::clamp(value * 255.0f + 0.5f, 0.0f, 255.0f));
}

// A texel of a level in linear light. With alpha: the colour times alpha, alpha, and the plain colour average for
// texels whose whole footprint is transparent (they still show through bilinear filtering at cut-out edges), one float
// unused. A texture opaque everywhere has one colour, both of those, and no more than it is kept.
constexpr int kBlended = 8, kOpaque = 4;

template <int N> struct Level
{
    uint32_t width = 0, height = 0;
    std::vector<float> texels; // N per texel
};

// The level under one of width x height texels, `texel(x, y)` giving an std::array<float, N>, clamped to its edge (odd
// sizes: the last row/column is taken twice).
template <int N, typename Fetch> Level<N> downsample(uint32_t width, uint32_t height, Fetch &&texel)
{
    Level<N> out;
    out.width = std::max(width / 2, 1u);
    out.height = std::max(height / 2, 1u);
    out.texels.resize(size_t(out.width) * out.height * N);
    float *o = out.texels.data();
    for (uint32_t y = 0; y < out.height; ++y)
    {
        const uint32_t y0 = std::min(2 * y, height - 1), y1 = std::min(2 * y + 1, height - 1);
        for (uint32_t x = 0; x < out.width; ++x, o += N)
        {
            const uint32_t x0 = std::min(2 * x, width - 1), x1 = std::min(2 * x + 1, width - 1);
            const std::array<float, N> a = texel(x0, y0), b = texel(x1, y0), c = texel(x0, y1), d = texel(x1, y1);
            for (int i = 0; i < N; ++i)
                o[i] = (a[i] + b[i] + c[i] + d[i]) * 0.25f;
        }
    }
    return out;
}

// A cut-out level's alpha: which texels pass the test at kCutoutReference (those whose alpha bin is at least `bin`) and
// the scale of the alpha around it.
constexpr int kBins = 4096;

int alpha_bin(float alpha)
{
    return int(std::clamp(alpha, 0.0f, 1.0f) * (kBins - 1) + 0.5f);
}

struct Cut
{
    int bin = 0;        // texels in this bin and above pass, the others fail (kBins: none passes)
    float scale = 1.0f; // their alpha's scale: the lowest passing bin lands on the reference
};

// The cut that makes `level` pass the test for `coverage` of its texels, as closely as its texels allow.
Cut coverage_cut(const Level<kBlended> &level, float coverage)
{
    std::vector<uint32_t> histogram(kBins, 0);
    const size_t texels = size_t(level.width) * level.height;
    for (size_t i = 0; i < texels; ++i)
        ++histogram[size_t(alpha_bin(level.texels[i * kBlended + 3]))];
    // The alpha t such that the texels at or above it come closest to `coverage`: scaled by ref / t they pass the
    // test. (Texels of one alpha pass or fail together: a level rarely hits the share exactly.)
    const double wanted = coverage * double(texels);
    double above = 0.0;
    int bin = kBins - 1;
    for (; bin > 0; --bin)
    {
        const double with = above + histogram[bin];
        if (with >= wanted)
        {
            if (wanted - above < with - wanted && bin + 1 < kBins)
                ++bin; // stopping above this bin is closer
            break;
        }
        above = with;
    }
    const float t = std::max(float(bin) / (kBins - 1), 1.0f / (kBins - 1));
    return {bin, (kCutoutReference / 255.0f) / t};
}

// `cut`: a cut-out level's (null: its alpha as it is). The cut decides each texel's side of the test: the scaled alpha,
// rounded to 8 bits, must not carry a failing texel over the reference (a 1x1 level of a small disk at 15 % coverage
// would turn opaque: a small sprite's grey square) nor a passing one under it.
std::vector<uint8_t> to_rgba8(const Level<kBlended> &level, const Cut *cut, TexelSpace texels)
{
    std::vector<uint8_t> out(size_t(level.width) * level.height * 4);
    const float *t = level.texels.data();
    const uint8_t *srgb = to_srgb_table().data();
    for (size_t i = 0; i < out.size(); i += 4, t += kBlended)
    {
        const float a = t[3];
        const bool weighted = a > 1.0f / 1024.0f;
        for (int c = 0; c < 3; ++c)
            out[i + c] =
                texels == TexelSpace::Colour ? to_srgb(srgb, weighted ? t[c] / a : t[4 + c]) : to_unit(t[4 + c]);
        int alpha = int(std::clamp(a * (cut ? cut->scale : 1.0f) * 255.0f + 0.5f, 0.0f, 255.0f));
        if (cut)
            alpha = alpha_bin(a) >= cut->bin ? std::max(alpha, int(kCutoutReference))
                                             : std::min(alpha, kCutoutReference - 1);
        out[i + 3] = uint8_t(alpha);
    }
    return out;
}

std::vector<uint8_t> to_rgba8(const Level<kOpaque> &level, const Cut *, TexelSpace texels)
{
    std::vector<uint8_t> out(size_t(level.width) * level.height * 4);
    const float *t = level.texels.data();
    const uint8_t *srgb = to_srgb_table().data();
    for (size_t i = 0; i < out.size(); i += 4, t += kOpaque)
    {
        for (int c = 0; c < 3; ++c)
            out[i + c] = texels == TexelSpace::Colour ? to_srgb(srgb, t[c]) : to_unit(t[c]);
        out[i + 3] = 255;
    }
    return out;
}

// The levels under the top one, `top(x, y)` its texels; `cutout`: the share of them that pass a cut-out's test.
template <int N, typename Fetch>
std::vector<std::vector<uint8_t>> chain_under(uint32_t width, uint32_t height, uint32_t levels,
                                              std::optional<float> cutout, TexelSpace texels, Fetch &&top)
{
    std::vector<std::vector<uint8_t>> chain;
    Level<N> level = downsample<N>(width, height, top);
    for (uint32_t l = 1; l < levels; ++l)
    {
        Cut cut;
        if constexpr (N == kBlended)
            if (cutout)
                cut = coverage_cut(level, *cutout);
        chain.push_back(to_rgba8(level, cutout ? &cut : nullptr, texels));
        if (l + 1 < levels)
            level = downsample<N>(level.width, level.height, [&](uint32_t x, uint32_t y) {
                std::array<float, N> texel;
                std::copy_n(level.texels.data() + (size_t(y) * level.width + x) * N, N, texel.data());
                return texel;
            });
    }
    return chain;
}
} // namespace

uint32_t full_mip_levels(uint32_t width, uint32_t height)
{
    uint32_t levels = 1;
    for (uint32_t size = std::max(width, height); size > 1; size >>= 1)
        ++levels;
    return levels;
}

bool is_cutout_alpha(const uint8_t *rgba, size_t texels)
{
    size_t below = 0, between = 0;
    for (size_t i = 0; i < texels; ++i)
    {
        const uint8_t a = rgba[i * 4 + 3];
        below += a < kCutoutReference;
        between += a > 24 && a < 232;
    }
    // Both sides present (at least 1 %), and the soft edge texels are a small part (a blended texture is not).
    return below * 100 >= texels && (texels - below) * 100 >= texels && between * 4 <= texels;
}

std::vector<std::vector<uint8_t>> build_mip_chain(const uint8_t *rgba, uint32_t width, uint32_t height, uint32_t levels,
                                                  bool cutout, TexelSpace texels)
{
    if (levels <= 1)
        return {};
    const std::array<float, 256> &linear = texels == TexelSpace::Colour ? to_linear_table() : to_unit_table();
    const size_t count = size_t(width) * height;
    const auto top = [&](uint32_t x, uint32_t y) { return rgba + (size_t(y) * width + x) * 4; };
    uint8_t least = 255;
    for (size_t i = 0; i < count; ++i)
        least = std::min(least, rgba[i * 4 + 3]);
    if (least == 255)
        return chain_under<kOpaque>(width, height, levels, std::nullopt, texels, [&](uint32_t x, uint32_t y) {
            const uint8_t *p = top(x, y);
            return std::array<float, kOpaque>{linear[p[0]], linear[p[1]], linear[p[2]], 1.0f};
        });
    std::optional<float> coverage;
    if (cutout)
    {
        size_t passed = 0;
        for (size_t i = 0; i < count; ++i)
            passed += rgba[i * 4 + 3] >= kCutoutReference;
        coverage = float(double(passed) / double(count));
    }
    return chain_under<kBlended>(width, height, levels, coverage, texels, [&](uint32_t x, uint32_t y) {
        const uint8_t *p = top(x, y);
        const float a = p[3] / 255.0f, red = linear[p[0]], green = linear[p[1]], blue = linear[p[2]];
        return std::array<float, kBlended>{red * a, green * a, blue * a, a, red, green, blue, 0.0f};
    });
}

} // namespace storm::texture
