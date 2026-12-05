#include "storm/fx/cloud_cubes.hpp"

#include "storm/fx/sky_model.hpp"

#include "parallel_for.hpp"

#include <storm_glm.h>

#include <glm/gtc/noise.hpp>

#include <algorithm>
#include <cmath>
#include <random>
#include <type_traits>

namespace storm::fx
{
uint8_t EncodeResponse(float response)
{
    const float v = std::clamp(response, 0.0f, 1.0f);
    const float c = v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
    return uint8_t(std::lround(c * 255.0f));
}

float DecodeResponse(uint8_t channel)
{
    const float c = float(channel) / 255.0f;
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

namespace
{
// A cube of one float per texel, faces in bgfx's order.
struct Field
{
    int size = 0;
    std::vector<float> v;

    float at(int face, int x, int y) const
    {
        return v[(size_t(face) * size_t(size) + size_t(y)) * size_t(size) + size_t(x)];
    }
    // Bilinear within the face `dir` falls on.
    float sample(glm::vec3 dir) const;
};

// The direction through texel (x, y) of `face` (unnormalised: its length grows towards the face's corners).
glm::vec3 TexelDirection(int face, int x, int y, int size)
{
    const float s = 2.0f * (float(x) + 0.5f) / float(size) - 1.0f;
    const float t = 2.0f * (float(y) + 0.5f) / float(size) - 1.0f;
    switch (face)
    {
    case 0:
        return {1.0f, -t, -s};
    case 1:
        return {-1.0f, -t, s};
    case 2:
        return {s, 1.0f, t};
    case 3:
        return {s, -1.0f, -t};
    case 4:
        return {s, -t, 1.0f};
    default:
        return {-s, -t, -1.0f};
    }
}

float Field::sample(glm::vec3 d) const
{
    const glm::vec3 a = glm::abs(d);
    int face;
    float s, t, m;
    if (a.x >= a.y && a.x >= a.z)
    {
        m = a.x;
        face = d.x > 0.0f ? 0 : 1;
        s = d.x > 0.0f ? -d.z : d.z;
        t = -d.y;
    }
    else if (a.y >= a.z)
    {
        m = a.y;
        face = d.y > 0.0f ? 2 : 3;
        s = d.x;
        t = d.y > 0.0f ? d.z : -d.z;
    }
    else
    {
        m = a.z;
        face = d.z > 0.0f ? 4 : 5;
        s = d.z > 0.0f ? d.x : -d.x;
        t = -d.y;
    }
    const float fx = std::clamp((s / m * 0.5f + 0.5f) * float(size) - 0.5f, 0.0f, float(size - 1));
    const float fy = std::clamp((t / m * 0.5f + 0.5f) * float(size) - 0.5f, 0.0f, float(size - 1));
    const int x0 = int(fx), y0 = int(fy);
    const int x1 = std::min(x0 + 1, size - 1), y1 = std::min(y0 + 1, size - 1);
    const float u = fx - float(x0), w = fy - float(y0);
    return glm::mix(glm::mix(at(face, x0, y0), at(face, x1, y0), u), glm::mix(at(face, x0, y1), at(face, x1, y1), u),
                    w);
}

// Octaves of simplex noise from `wavelength` down, each half as long and as strong; an octave shorter than about
// four times the texel's footprint on the layer fades out (its mean, 0), so the horizon does not alias.
float Octaves(glm::vec2 p, float wavelength, int octaves, float footprint)
{
    float sum = 0.0f, weight = 0.0f, amplitude = 1.0f;
    for (int i = 0; i < octaves; ++i, wavelength *= 0.5f, amplitude *= 0.5f)
    {
        const float keep = 1.0f - glm::smoothstep(0.125f, 0.25f, footprint / wavelength);
        weight += amplitude;
        if (keep <= 0.0f)
            continue;
        // Offsets keep the octaves from lining up at the origin.
        const float n = glm::simplex(p / wavelength + glm::vec2(float(i) * 17.3f, float(i) * -9.1f));
        sum += amplitude * keep * n;
    }
    return sum / weight;
}

// Where `dir` meets a layer `height` metres up.
glm::vec2 OnLayer(glm::vec3 dir, float height)
{
    return glm::vec2(dir.x, dir.z) * (height / dir.y);
}

// ---- the cumulus: the density and light of Schneider's clouds ("The Real-time Volumetric Cloudscapes of Horizon
// Zero Dawn", SIGGRAPH 2015), baked once into the cubes instead of marched per frame ----

// A tileable scalar volume of n^3 voxels over `period` metres, with its box-filtered levels down to 8^3.
struct Volume
{
    std::vector<std::vector<float>> levels;
    int n = 0;
    float period = 0.0f;

    float voxel(int level, int x, int y, int z) const
    {
        const int m = n >> level;
        x &= m - 1;
        y &= m - 1;
        z &= m - 1;
        return levels[size_t(level)][(size_t(z) * size_t(m) + size_t(y)) * size_t(m) + size_t(x)];
    }
    float trilinear(int level, glm::vec3 p) const
    {
        const glm::vec3 q = p / period * float(n >> level) - 0.5f;
        const glm::vec3 f = glm::floor(q), t = q - f;
        const int x = int(f.x), y = int(f.y), z = int(f.z);
        const float c00 = glm::mix(voxel(level, x, y, z), voxel(level, x + 1, y, z), t.x);
        const float c10 = glm::mix(voxel(level, x, y + 1, z), voxel(level, x + 1, y + 1, z), t.x);
        const float c01 = glm::mix(voxel(level, x, y, z + 1), voxel(level, x + 1, y, z + 1), t.x);
        const float c11 = glm::mix(voxel(level, x, y + 1, z + 1), voxel(level, x + 1, y + 1, z + 1), t.x);
        return glm::mix(glm::mix(c00, c10, t.y), glm::mix(c01, c11, t.y), t.z);
    }
    // Filtered to `footprint` metres: between the two levels whose voxels bracket it.
    float sample(glm::vec3 p, float footprint) const
    {
        const float lod = std::clamp(std::log2(footprint / (period / float(n))), 0.0f, float(levels.size() - 1));
        const int l0 = int(lod), l1 = std::min(l0 + 1, int(levels.size()) - 1);
        const float a = trilinear(l0, p);
        return l1 == l0 || lod == float(l0) ? a : glm::mix(a, trilinear(l1, p), lod - float(l0));
    }
};

Volume MakeVolume(int n, float period, ParallelFor &workers, float (*value)(glm::vec3))
{
    Volume v;
    v.n = n;
    v.period = period;
    v.levels.emplace_back(size_t(n) * size_t(n) * size_t(n));
    workers.run(size_t(n), [&](size_t z) {
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
                v.levels[0][(z * size_t(n) + size_t(y)) * size_t(n) + size_t(x)] =
                    value((glm::vec3(float(x), float(y), float(z)) + 0.5f) / float(n));
    });
    for (int m = n / 2; m >= 8; m /= 2)
    {
        std::vector<float> next(size_t(m) * size_t(m) * size_t(m));
        const int level = int(v.levels.size()) - 1;
        for (int z = 0; z < m; ++z)
            for (int y = 0; y < m; ++y)
                for (int x = 0; x < m; ++x)
                {
                    float sum = 0.0f;
                    for (int k = 0; k < 8; ++k)
                        sum += v.voxel(level, 2 * x + (k & 1), 2 * y + (k >> 1 & 1), 2 * z + (k >> 2));
                    next[(size_t(z) * size_t(m) + size_t(y)) * size_t(m) + size_t(x)] = sum / 8.0f;
                }
        v.levels.push_back(std::move(next));
    }
    return v;
}

// Inverted Worley noise ("A cellular texture basis function", SIGGRAPH 1996) over the unit cube, `cells` to a side and
// wrapping: 1 at a cell's feature point, falling to 0 a cell away. GLM has gradient noises only.
float Worley(glm::vec3 p, int cells)
{
    const glm::vec3 q = p * float(cells);
    const glm::ivec3 cell = glm::ivec3(glm::floor(q));
    float nearest = 1.0f;
    for (int z = -1; z <= 1; ++z)
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x)
            {
                const glm::ivec3 c = cell + glm::ivec3(x, y, z);
                const glm::ivec3 w = (c % cells + cells) % cells;
                uint32_t h = uint32_t(w.x) * 73856093u ^ uint32_t(w.y) * 19349663u ^ uint32_t(w.z) * 83492791u;
                h = (h ^ (h >> 13)) * 0x5bd1e995u;
                h ^= h >> 15;
                const glm::vec3 jitter{float(h & 0x3ffu) / 1024.0f, float(h >> 10 & 0x3ffu) / 1024.0f,
                                       float(h >> 20 & 0x3ffu) / 1024.0f};
                nearest = std::min(nearest, glm::length(glm::vec3(c) + jitter - q));
            }
    return 1.0f - nearest;
}

// The dilated noise's value below which the shape is empty.
constexpr float kShapeFloor = 0.45f;

// The clouds' shape: Perlin noise dilated by an inverted Worley FBM (Schneider 2015, "Perlin-Worley"), tileable
// (GLM's periodic Perlin noise).
float PerlinWorley(glm::vec3 p)
{
    float perlin = 0.0f, amplitude = 1.0f, weight = 0.0f;
    for (int f = 2; f <= 8; f *= 2, amplitude *= 0.5f)
    {
        perlin += amplitude * glm::perlin(p * float(f), glm::vec3(float(f)));
        weight += amplitude;
    }
    perlin = std::clamp(0.5f + 0.7f * perlin / weight, 0.0f, 1.0f);
    const float worley = 0.625f * Worley(p, 3) + 0.25f * Worley(p, 6) + 0.125f * Worley(p, 12);
    // remap(perlin, 0, 1, worley, 1), then stretched so the densest masses rise as towers over the cut of a middle
    // cover rather than all standing about as high.
    const float dilated = worley + perlin * (1.0f - worley);
    return std::clamp((dilated - kShapeFloor) / (1.0f - kShapeFloor), 0.0f, 1.0f);
}

// The edges' erosion: one higher-frequency Worley octave (Schneider 2015).
float Erosion(glm::vec3 p)
{
    return Worley(p, 8);
}

// The shape repeats every kShapePeriod metres, the erosion every kErosionPeriod; their volumes' sides (voxels).
constexpr float kShapePeriod = 6000.0f, kErosionPeriod = 1600.0f;
constexpr int kShapeVoxels = 64, kErosionVoxels = 32;
// How far the erosion eats into the shape (Schneider 2015: remap(shape, erosion * kErode, 1, 0, 1)).
constexpr float kErode = 0.3f;
// The cut's edge (CoverCut::edge): the cumulus' firm, the upper sheet's wide, so its cells fade out at their rims.
constexpr float kBaseEdge = 0.08f, kUpperEdge = 0.3f;

// A field over the layer's plane out to kPlaneReach metres, tabulated every kPlaneCell metres: the large-scale fields
// (the clouds' groups, the warp of their pattern), smooth enough for bilinear lookups.
struct Plane
{
    static constexpr float kCell = 1000.0f, kReach = 200000.0f;
    static constexpr int kSide = int(2.0f * kReach / kCell) + 1;
    std::vector<float> v = std::vector<float>(size_t(kSide) * size_t(kSide));

    float at(glm::vec2 p) const
    {
        const glm::vec2 q = glm::clamp((p + kReach) / kCell, 0.0f, float(kSide - 1) - 0.001f);
        const int x = int(q.x), z = int(q.y);
        const float u = q.x - float(x), w = q.y - float(z);
        const auto cell = [&](int i, int j) { return v[size_t(j) * kSide + size_t(i)]; };
        return glm::mix(glm::mix(cell(x, z), cell(x + 1, z), u), glm::mix(cell(x, z + 1), cell(x + 1, z + 1), u), w);
    }
    template <typename Value> static Plane Make(ParallelFor &workers, Value &&value)
    {
        Plane plane;
        workers.run(size_t(kSide), [&](size_t z) {
            for (int x = 0; x < kSide; ++x)
                plane.v[z * kSide + size_t(x)] = value(glm::vec2(float(x), float(z)) * kCell - kReach);
        });
        return plane;
    }
};

// What a seed draws of a sky: where the pattern's tiles lie and how they are turned, and the large-scale fields'
// offsets. The numbers come from std::mt19937, whose sequence the standard fixes, so a seed draws the same sky on
// every device.
struct Pattern
{
    glm::vec2 shape_shift{0.0f}, erosion_shift{0.0f}, field_shift{0.0f}, second_shift{0.0f};
    glm::mat2 turn{1.0f}, second_turn{1.0f};

    explicit Pattern(uint32_t seed)
    {
        std::mt19937 draw(seed);
        const auto unit = [&] { return float(draw() >> 8) / float(1u << 24); };
        const auto shift = [&](float range) { return glm::vec2(unit(), unit()) * range; };
        const auto rotation = [](float angle) {
            return glm::mat2(std::cos(angle), std::sin(angle), -std::sin(angle), std::cos(angle));
        };
        const float angle = glm::two_pi<float>() * unit();
        turn = rotation(angle);
        shape_shift = shift(kShapePeriod);
        erosion_shift = shift(kErosionPeriod);
        field_shift = shift(1.0e6f);
        // The second lattice of the shape stands at a turn of about the golden angle to the first, so the two never
        // line up again.
        second_turn = rotation(angle + 2.39996f + 0.5f * unit());
        second_shift = shift(kShapePeriod);
    }
};

// The shape and erosion volumes depend on nothing a seed changes: made once, on the first sky's load.
const Volume &ShapeVolume(ParallelFor &workers)
{
    static const Volume volume = MakeVolume(kShapeVoxels, kShapePeriod, workers, PerlinWorley);
    return volume;
}
const Volume &ErosionVolume(ParallelFor &workers)
{
    static const Volume volume = MakeVolume(kErosionVoxels, kErosionPeriod, workers, Erosion);
    return volume;
}

// How far the large-scale warp moves the pattern (metres) and its wavelength: it bends the shape's tiles, so the
// rows they would line up in towards the horizon do not show.
constexpr float kWarp = 900.0f, kWarpWavelength = 11000.0f;
// The shape volume repeats every kShapePeriod: alone, its copies would stand at that even spacing in a row towards the
// horizon. A second lookup of it, turned (Pattern::second_turn) and kSecondScale times larger, takes over in patches
// about kSecondWavelength across (kSecondSpan the share of the way between them they blend over): the clouds' sizes
// vary and no copy of a group recurs at a fixed spacing.
constexpr float kSecondScale = 1.37f, kSecondWavelength = 9000.0f, kSecondSpan = 0.3f;

struct Cumulus
{
    const Volume &shape, &erosion;
    Pattern pattern;
    glm::vec2 shift; // how far the layer has drifted (metres)
    // Groups of clouds and clear stretches tens of kilometres across: a factor on the shape; the warp's two
    // components; the share of the second lookup of the shape (0..1).
    Plane masses, warp_x, warp_z, second;

    // The cumulus' height profile at `h` (0 base .. 1 the highest top): a sharp rise over the base (flat bases) and a
    // steady fall to the top, so a cut at `c` keeps a cloud up to 1 - c / shape: its top rises with the shape as
    // rounded as the shape is. A profile flat over the base puts most of a cloud's top at one height with walls at
    // its rim: far off, rows of flat-topped blocks.
    static float Gradient(float h)
    {
        return glm::smoothstep(0.0f, 0.05f, h) * std::max(1.0f - h, 0.0f);
    }
    // At `p` (x, height over the base, z; metres), filtered to `footprint` metres. Where it cannot pass `above` (0 or
    // more) it is some value no higher: the erosion only takes away.
    float Density(glm::vec3 p, float footprint, float above = -1.0f) const
    {
        const float g = Gradient(p.y / kCloudDepth);
        if (g <= 0.0f)
            return 0.0f;
        // The large-scale fields are tabulated about the eye, already moved by the drift.
        const glm::vec2 plane{p.x, p.z};
        const glm::vec2 warped = plane - shift + kWarp * glm::vec2(warp_x.at(plane), warp_z.at(plane));
        const glm::vec2 q = pattern.turn * warped;
        const glm::vec2 s = q + pattern.shape_shift, e = q + pattern.erosion_shift;
        const float share = second.at(plane);
        float form = share < 1.0f ? shape.sample({s.x, p.y, s.y}, footprint) : 0.0f;
        if (share > 0.0f)
        {
            const glm::vec2 t = pattern.second_turn * warped / kSecondScale + pattern.second_shift;
            form = glm::mix(form, shape.sample({t.x, p.y, t.y}, footprint / kSecondScale), share);
        }
        const float base = form * masses.at(plane) * g;
        if (above >= 0.0f && base <= above)
            return base;
        // Finer than the footprint the erosion is its mean.
        const float eroded = glm::mix(erosion.sample({e.x, p.y, e.y}, footprint), 0.5f,
                                      glm::smoothstep(0.25f, 0.5f, footprint / (kErosionPeriod / 8.0f)));
        const float floor = eroded * kErode;
        return (base - floor) / (1.0f - floor);
    }
};

float RainDensity(glm::vec2 p, float footprint)
{
    const glm::vec2 warp{Octaves(p, 3000.0f, 2, footprint), Octaves(p + glm::vec2(9100.0f), 3000.0f, 2, footprint)};
    return 0.5f + 0.5f * Octaves(p + 900.0f * warp, 7000.0f, 5, footprint);
}

// Per texel of a layer: the alpha the cover thresholds (the pixel is cloud where that passes the threshold, at any
// cover), its solid angle above the horizon and the six responses where the eye meets the cloud.
using Response = std::array<float, 6>; // to light from +x, +y, +z, -x, -y, -z

// A texel's alpha and solid angle.
struct Coverage
{
    float alpha = 0.0f, weight = 0.0f;
};

struct Texel : Coverage
{
    Response response{};
};

// Texel `i` of a cube of `size` from a cube of `n` texels a face (no larger), bilinear within the face; `at(j)`: the
// smaller cube's texel j (a float or an array of them).
template <typename At> auto FaceBilinear(size_t i, int size, int n, At &&at)
{
    const size_t face_texels = size_t(size) * size_t(size), in = i % face_texels;
    const size_t face = i / face_texels;
    const float r = float(n) / float(size);
    const auto coord = [&](size_t c, int &c0, int &c1) {
        const float f = std::clamp((float(c) + 0.5f) * r - 0.5f, 0.0f, float(n - 1));
        c0 = int(f);
        c1 = std::min(c0 + 1, n - 1);
        return f - float(c0);
    };
    int x0, x1, y0, y1;
    const float fx = coord(in % size_t(size), x0, x1), fy = coord(in / size_t(size), y0, y1);
    const auto texel = [&](int x, int y) -> decltype(auto) {
        return at((face * size_t(n) + size_t(y)) * size_t(n) + size_t(x));
    };
    std::remove_cvref_t<decltype(texel(0, 0))> out;
    const auto lerp = [&](const auto &a, const auto &b, const auto &c, const auto &d) {
        return glm::mix(glm::mix(a, b, fx), glm::mix(c, d, fx), fy);
    };
    if constexpr (std::is_floating_point_v<decltype(out)>)
        out = lerp(texel(x0, y0), texel(x1, y0), texel(x0, y1), texel(x1, y1));
    else
        for (size_t c = 0; c < out.size(); ++c)
            out[c] = lerp(texel(x0, y0)[c], texel(x1, y0)[c], texel(x0, y1)[c], texel(x1, y1)[c]);
    return out;
}

// A made layer: its texels' coverage at `size`, their responses on a cube of `light_size` (the same or smaller, taken
// bilinearly within each face), so the largest cube does not hold six responses a texel.
struct Layer
{
    int size = 0, light_size = 0;
    std::vector<Coverage> texels;
    std::vector<Response> light;

    Response ResponseAt(size_t i) const
    {
        if (light_size == size)
            return light[i];
        return FaceBilinear(i, size, light_size, [&](size_t j) -> const Response & { return light[j]; });
    }
};

// A layer whose responses are its texels' own.
Layer Whole(const std::vector<Texel> &texels, int size)
{
    Layer out{size, size, {}, {}};
    out.texels.reserve(texels.size());
    out.light.reserve(texels.size());
    for (const Texel &t : texels)
    {
        out.texels.push_back(t);
        out.light.push_back(t.response);
    }
    return out;
}

// The texel's solid angle (`weight`) and angular width.
void TexelSize(glm::vec3 raw, int size, float &weight, float &angle)
{
    const float len2 = glm::dot(raw, raw);
    weight = 4.0f / float(size * size) / (len2 * std::sqrt(len2));
    angle = 2.0f / float(size) / std::sqrt(len2);
}

// The six axes' order in a Response.
const std::array<glm::vec3, 6> kAxes = {{{1.0f, 0.0f, 0.0f},
                                         {0.0f, 1.0f, 0.0f},
                                         {0.0f, 0.0f, 1.0f},
                                         {-1.0f, 0.0f, 0.0f},
                                         {0.0f, -1.0f, 0.0f},
                                         {0.0f, 0.0f, -1.0f}}};

// The cube's texels by face and row, from `texel(raw direction)`.
template <typename Make> auto ForTexels(int size, ParallelFor &workers, Make &&texel)
{
    std::vector<decltype(texel(glm::vec3{}))> texels(size_t(6) * size_t(size) * size_t(size));
    workers.run(size_t(6 * size), [&](size_t row) {
        const int face = int(row) / size, y = int(row) % size;
        for (int x = 0; x < size; ++x)
            texels[row * size_t(size) + size_t(x)] = texel(TexelDirection(face, x, y, size));
    });
    return texels;
}

// ---- the rain deck: one cloud about kRainDepth deep, its base lower where it is denser ----

bool InDeck(float density, float height)
{
    const float h = height / kRainDepth;
    return h >= 0.35f * (1.0f - density) && h <= 0.45f + 0.55f * density;
}

// Light through a cloud of optical depth `tau`: single scattering and two broader terms for the light scattered many
// times (Wrenninge's octaves, "Production volume rendering", SIGGRAPH 2017).
float Scattered(float tau)
{
    return 0.6f * std::exp(-tau) + 0.3f * std::exp(-tau * 0.25f) + 0.1f * std::exp(-tau * 0.0625f);
}

// Light through `path` metres of the deck.
float DeckResponse(float path)
{
    constexpr float kExtinction = 1.0f / 120.0f; // per metre
    return Scattered(path * kExtinction);
}

Texel MarchDeck(const Field &field, glm::vec3 raw, int size)
{
    Texel out;
    const glm::vec3 v = glm::normalize(raw);
    if (v.y <= 0.0f)
        return out;
    float angle;
    TexelSize(raw, size, out.weight, angle);
    out.alpha = 1.0f;
    const auto inside = [&](glm::vec2 p, float height) { return InDeck(field.sample({p.x, kCloudBase, p.y}), height); };
    // The eye meets the deck's base.
    const float near = kCloudBase / v.y, far = near + std::min(kRainDepth / v.y, 40000.0f);
    float s = near;
    while (s < far && !inside(glm::vec2(v.x, v.z) * s, v.y * s - kCloudBase))
        s += std::max(30.0f, 0.5f * s * angle);
    const glm::vec2 at = glm::vec2(v.x, v.z) * s;
    const float y = std::max(v.y * s - kCloudBase, 0.0f);
    // Up to its top, down to its base, and through it along the four horizontal axes.
    constexpr int kSteps = 10;
    constexpr float kStep = 60.0f;
    float up = 0.0f;
    for (int i = 1; i <= kSteps * 2 && inside(at, y + kStep * float(i)); ++i)
        up += kStep;
    out.response[1] = DeckResponse(up);
    out.response[4] = DeckResponse(y);
    for (const size_t k : {size_t(0), size_t(2), size_t(3), size_t(5)})
    {
        float path = 0.0f;
        for (int i = 1; i <= kSteps; ++i)
            path += inside(at + glm::vec2(kAxes[k].x, kAxes[k].z) * (kStep * float(i)), y) ? kStep : 0.0f;
        out.response[k] = DeckResponse(path);
    }
    return out;
}

// ---- the upper layer: altocumulus, a sheet of rounded cells kUpperBase up ----

// The sheet's thickness where its field is full (metres).
constexpr float kUpperDepth = 400.0f;
// The cells' size, their groups' size, the warp of their outlines and its wavelength (metres).
constexpr float kUpperCell = 1100.0f, kUpperGroups = 16000.0f, kUpperWarp = 250.0f, kUpperWarpWavelength = 3000.0f;
// Cells' mean value over a plane (measured: 0.570 over 2 * 10^5 random points).
constexpr float kCellsMean = 0.57f;

// A cellular field over the plane in cells of `cell` metres: 1 at a cell's feature point falling to 0 a cell away
// (Worley 1996, not tiled), its mean where the footprint spans a quarter of a cell or more.
float Cells(glm::vec2 p, float cell, float footprint)
{
    const float fade = glm::smoothstep(0.125f, 0.25f, footprint / cell);
    if (fade >= 1.0f)
        return kCellsMean;
    const glm::vec2 q = p / cell;
    const glm::ivec2 at = glm::ivec2(glm::floor(q));
    float nearest = 2.0f;
    for (int z = -1; z <= 1; ++z)
        for (int x = -1; x <= 1; ++x)
        {
            const glm::ivec2 c = at + glm::ivec2(x, z);
            uint32_t h = uint32_t(c.x) * 73856093u ^ uint32_t(c.y) * 19349663u;
            h = (h ^ (h >> 13)) * 0x5bd1e995u;
            h ^= h >> 15;
            const glm::vec2 jitter{float(h & 0xffffu) / 65536.0f, float(h >> 16) / 65536.0f};
            nearest = std::min(nearest, glm::length(glm::vec2(c) + jitter - q));
        }
    return glm::mix(std::max(1.0f - nearest, 0.0f), kCellsMean, fade);
}

// The sheet's field at `p` on its plane (0 clear .. 1 thickest), filtered to `footprint` metres: fields of rounded
// altocumulus cells about kUpperCell across, each its own size and shape (the cells' jitter, broken by noise at a
// third of their size), in groups and clear stretches kUpperGroups across, with a faint veil of thin high cloud over
// part of the groups. A small warp (kUpperWarp over kUpperWarpWavelength) only bends the cells' outlines: a strong one
// draws them out into curved streaks.
float UpperDensity(const Pattern &pattern, glm::vec2 p, float footprint)
{
    const glm::vec2 q = pattern.turn * p + pattern.field_shift;
    const float groups = 0.5f + 0.5f * Octaves(q + glm::vec2(31000.0f, -17000.0f), kUpperGroups, 3, footprint);
    const glm::vec2 warp{Octaves(q + glm::vec2(7100.0f, -2300.0f), kUpperWarpWavelength, 2, footprint),
                         Octaves(q + glm::vec2(-4100.0f, 9900.0f), kUpperWarpWavelength, 2, footprint)};
    const glm::vec2 w = q + kUpperWarp * warp;
    const float breakup = 0.5f + 0.5f * Octaves(w + glm::vec2(-23000.0f, 5100.0f), kUpperCell / 3.0f, 2, footprint);
    const float cells = glm::smoothstep(0.3f, 0.75f, 0.75f * Cells(w, kUpperCell, footprint) + 0.25f * breakup);
    const float veil =
        0.3f *
        glm::smoothstep(0.55f, 0.85f, 0.5f + 0.5f * Octaves(q + glm::vec2(15000.0f, 8000.0f), 6000.0f, 3, footprint));
    return std::max(cells * glm::smoothstep(0.35f, 0.6f, groups), veil * glm::smoothstep(0.2f, 0.5f, groups));
}

// The eye meets the sheet at its base: the light from below comes straight through, from above through its
// thickness there, from the sides through the sheet along each axis (the field sampled where those paths cross it).
Texel MarchUpper(const Field &field, glm::vec3 raw, int size)
{
    Texel out;
    const glm::vec3 v = glm::normalize(raw);
    if (v.y <= 0.0f)
        return out;
    float angle;
    TexelSize(raw, size, out.weight, angle);
    const glm::vec2 at = OnLayer(v, kUpperBase);
    const auto density = [&](glm::vec2 p) { return field.sample({p.x, kUpperBase, p.y}); };
    const float here = density(at);
    // Low over the horizon the sheet lies a hundred kilometres away and more: it fades into the haze.
    out.alpha = here * glm::smoothstep(0.03f, 0.15f, v.y);
    out.response[1] = DeckResponse(kUpperDepth * here);
    out.response[4] = 1.0f;
    constexpr int kSteps = 10;
    constexpr float kStep = 100.0f;
    for (const size_t k : {size_t(0), size_t(2), size_t(3), size_t(5)})
    {
        float path = 0.0f;
        for (int i = 1; i <= kSteps; ++i)
            path += kStep *
                    glm::smoothstep(0.3f, 0.6f, density(at + glm::vec2(kAxes[k].x, kAxes[k].z) * (kStep * float(i))));
        out.response[k] = DeckResponse(path);
    }
    return out;
}

Layer MakeUpper(ParallelFor &workers, const Pattern &pattern, glm::vec2 shift)
{
    const int size = kUpperCloudSize;
    Field field;
    field.size = size;
    field.v.assign(size_t(6) * size_t(size) * size_t(size), 0.0f);
    workers.run(size_t(6 * size), [&](size_t row) {
        const int face = int(row) / size, y = int(row) % size;
        for (int x = 0; x < size; ++x)
        {
            const glm::vec3 raw = TexelDirection(face, x, y, size);
            const glm::vec3 v = glm::normalize(raw);
            const glm::vec3 up = glm::normalize(glm::vec3(v.x, std::max(v.y, 0.01f), v.z));
            const float angle = 2.0f / float(size) / std::sqrt(glm::dot(raw, raw));
            field.v[row * size_t(size) + size_t(x)] =
                UpperDensity(pattern, OnLayer(up, kUpperBase) - shift, kUpperBase * angle / (up.y * up.y));
        }
    });
    return Whole(ForTexels(size, workers, [&](glm::vec3 raw) { return MarchUpper(field, raw, size); }), size);
}

// ---- the cumulus ----

// The cumulus' alpha and light are worked out on a cube of half the faces' size: they change slowly across the sky.
constexpr int kCumulusLightSize = kBaseCloudSize / 2;

// Along the view ray from the base to the highest top, in steps (`visit`'s third argument, metres) no finer than the
// width of a texel of `step_angle` there, the volumes filtered to a texel of `angle`.
template <typename Visit> void ViewRay(glm::vec3 v, float step_angle, float angle, Visit &&visit)
{
    const float near = kCloudBase / v.y, far = near + std::min(kCloudDepth / v.y, 40000.0f);
    for (float s = near; s <= far;)
    {
        const float step = std::max(80.0f, 0.5f * s * step_angle);
        const glm::vec3 p = v * s - glm::vec3(0.0f, kCloudBase, 0.0f);
        if (!visit(p, std::max(s * angle, 40.0f), step))
            break;
        s += step;
    }
}

// The alpha along `raw` on a cube of `n` texels a face: the largest density along its view ray, the volumes filtered
// to a texel of `fine` texels a face, so a cut keeps the pixel where any cloud on the ray passes it (low clouds stand
// up from the horizon, seen from the side).
float CumulusAlpha(const Cumulus &clouds, glm::vec3 raw, int n, int fine)
{
    const glm::vec3 v = glm::normalize(raw);
    if (v.y <= 0.0f)
        return 0.0f;
    const float angle = 2.0f / float(n) / std::sqrt(glm::dot(raw, raw));
    float densest = 0.0f;
    ViewRay(v, angle, angle * float(n) / float(fine), [&](glm::vec3 p, float footprint, float) {
        // Higher up nothing denser can be met.
        if (Cumulus::Gradient(p.y / kCloudDepth) < densest)
            return false;
        densest = std::max(densest, clouds.Density(p, footprint, densest));
        return true;
    });
    return densest;
}

// The light from each axis as the eye sees it along `raw`: at the points its view ray passes through the cloud the
// `cut` keeps (or, for a cloud only a larger cover keeps, nearly its densest), each weighted by the share of the view
// it takes (the transmittance before it times its opacity): near the horizon neighbouring texels' rays meet clouds
// kilometres apart, and the light of the one point where each first passes the cut would jump from texel to texel.
// The light through the cloud by the scattering octaves, the density above the cut being the extinction (Schneider
// 2015).
void CumulusLight(const Cumulus &clouds, glm::vec3 raw, int size, float cut, Texel &out)
{
    const glm::vec3 v = glm::normalize(raw);
    if (v.y <= 0.0f)
        return;
    const float angle = 2.0f / float(size) / std::sqrt(glm::dot(raw, raw));
    const float seen_cut = std::min(cut, out.alpha - 0.02f);
    constexpr float kExtinction = 1.0f / 40.0f; // per metre at a density one above the cut
    constexpr int kLightSteps = 4;
    constexpr float kLightStep = 180.0f; // metres
    // The view is taken as fully covered below this transmittance; a faint cloud is lit from at most kSeenPoints
    // points along the ray (each costs 6 * kLightSteps lookups of the density).
    constexpr float kSeenThrough = 0.05f;
    constexpr int kSeenPoints = 4;
    Response sum{};
    float weight = 0.0f, through = 1.0f;
    int points = 0;
    ViewRay(v, angle, angle, [&](glm::vec3 p, float footprint, float step) {
        const float above = clouds.Density(p, footprint, std::max(seen_cut, 0.0f)) - seen_cut;
        if (above <= 0.0f)
            return true;
        const float opacity = 1.0f - std::exp(-kExtinction * above / (1.0f - seen_cut) * step);
        const float w = through * opacity;
        through -= w;
        weight += w;
        for (size_t k = 0; k < kAxes.size(); ++k)
        {
            float depth = 0.0f;
            for (int i = 1; i <= kLightSteps; ++i)
            {
                const glm::vec3 q = p + kAxes[k] * (kLightStep * (float(i) - 0.5f));
                if (q.y < 0.0f || q.y > kCloudDepth)
                    break;
                depth += std::max(clouds.Density(q, footprint, cut) - cut, 0.0f) / (1.0f - cut) * kLightStep;
            }
            // A cumulus' shaded side and base take the sun's light scattered through it, not only what passes
            // straight.
            sum[k] += w * Scattered(kExtinction * depth);
        }
        return through > kSeenThrough && ++points < kSeenPoints;
    });
    for (size_t k = 0; k < kAxes.size(); ++k)
        out.response[k] = weight > 0.0f ? sum[k] / weight : 1.0f;
}

// The alpha at or above which the share `cover` of the weighted texels lies, for each step of the cover.
std::array<float, kCoverSteps + 1> CoverThresholds(const std::vector<Coverage> &texels, float edge)
{
    std::vector<std::pair<float, float>> sorted; // alpha, weight; densest first
    float total = 0.0f;
    for (const Coverage &t : texels)
        if (t.weight > 0.0f)
        {
            sorted.emplace_back(t.alpha, t.weight);
            total += t.weight;
        }
    std::ranges::sort(sorted, std::greater<>{});
    std::array<float, kCoverSteps + 1> threshold{};
    float above = 0.0f;
    size_t i = 0;
    for (int step = 0; step <= kCoverSteps; ++step)
    {
        const float want = total * float(step) / float(kCoverSteps);
        while (i < sorted.size() && above + sorted[i].second < want)
            above += sorted[i++].second;
        threshold[size_t(step)] = sorted[std::min(i, sorted.size() - 1)].first;
    }
    // Nothing covered: above the densest texel.
    threshold[0] = sorted.front().first + edge;
    return threshold;
}

float Opacity(float alpha, CoverCut::Remap remap)
{
    return std::clamp((alpha - remap.from) * remap.scale, 0.0f, 1.0f);
}

// The responses scaled so their means over the clouds (opacity-weighted) are Caribbean Legend's cubes' (`positive`,
// `negative`), written premultiplied by the alpha.
CloudCube Pack(const Layer &layer, glm::vec3 positive, glm::vec3 negative, CoverCut::Remap mean_cover)
{
    const std::vector<Coverage> &texels = layer.texels;
    std::array<double, 6> sum{};
    double weight = 0.0;
    for (size_t i = 0; i < texels.size(); ++i)
    {
        const double w = double(texels[i].weight) * Opacity(texels[i].alpha, mean_cover);
        if (w <= 0.0)
            continue;
        const Response r = layer.ResponseAt(i);
        for (size_t c = 0; c < 6; ++c)
            sum[c] += w * r[c];
        weight += w;
    }
    const std::array<float, 6> target = {positive.x, positive.y, positive.z, negative.x, negative.y, negative.z};
    std::array<float, 6> gain{};
    for (size_t c = 0; c < 6; ++c)
        gain[c] = target[c] / float(std::max(sum[c] / weight, 1e-6));
    // The scale leaves out the brightest few texels (clamped): the 8 bits go to the rest. Every few texels of a large
    // cube tell it as well.
    const size_t stride = std::max<size_t>(texels.size() / (size_t(1) << 17), 1);
    std::vector<float> values;
    for (size_t i = 0; i < texels.size(); i += stride)
        if (texels[i].weight > 0.0f)
        {
            const Response r = layer.ResponseAt(i);
            for (size_t c = 0; c < 6; ++c)
                values.push_back(r[c] * gain[c]);
        }
    const auto top = values.begin() + std::ptrdiff_t(values.size() * 995 / 1000);
    std::ranges::nth_element(values, top);
    CloudCube cube;
    cube.size = layer.size;
    cube.radiance_scale = *top;
    cube.a.resize(texels.size() * 4);
    cube.b.resize(texels.size() * 4);
    const auto byte = [](float v) { return uint8_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
    for (size_t i = 0; i < texels.size(); ++i)
    {
        const float alpha = texels[i].alpha;
        const Response r = layer.ResponseAt(i);
        const float k = alpha / cube.radiance_scale;
        for (size_t c = 0; c < 3; ++c)
        {
            cube.a[i * 4 + c] = EncodeResponse(r[c] * gain[c] * k);
            cube.b[i * 4 + c] = EncodeResponse(r[c + 3] * gain[c + 3] * k);
        }
        cube.a[i * 4 + 3] = byte(alpha);
        cube.b[i * 4 + 3] = 255;
    }
    return cube;
}

Layer MakeCumulus(ParallelFor &workers, const Pattern &pattern, glm::vec2 shift)
{
    const glm::vec2 at = pattern.field_shift - shift;
    const Cumulus clouds{
        ShapeVolume(workers),
        ErosionVolume(workers),
        pattern,
        shift,
        Plane::Make(workers,
                    [&](glm::vec2 p) {
                        return glm::mix(0.55f, 1.15f, 0.5f + 0.5f * Octaves(p + at, 24000.0f, 2, Plane::kCell));
                    }),
        Plane::Make(
            workers,
            [&](glm::vec2 p) { return Octaves(p + at + glm::vec2(5300.0f, 0.0f), kWarpWavelength, 2, Plane::kCell); }),
        Plane::Make(
            workers,
            [&](glm::vec2 p) { return Octaves(p + at + glm::vec2(0.0f, 7700.0f), kWarpWavelength, 2, Plane::kCell); }),
        Plane::Make(workers, [&](glm::vec2 p) {
            const float n = Octaves(p + at + glm::vec2(-12100.0f, 3900.0f), kSecondWavelength, 2, Plane::kCell);
            return glm::smoothstep(-kSecondSpan, kSecondSpan, n);
        })};
    // The alpha, like the light, is worked out on the half-size cube (filtered to the full size's texels) and taken
    // bilinearly to the full size: the largest density along neighbouring rays changes smoothly (measured against the
    // full-size march: 0.7 % of the sky changes sides of the cut at half cover, a quarter of the time).
    constexpr int n = kCumulusLightSize, N = kBaseCloudSize;
    const std::vector<float> alpha =
        ForTexels(n, workers, [&](glm::vec3 raw) { return CumulusAlpha(clouds, raw, n, N); });
    Layer out{N, n, {}, {}};
    out.texels.resize(size_t(6) * N * N);
    workers.run(size_t(6 * N), [&](size_t row) {
        const int face = int(row) / N, y = int(row) % N;
        for (int x = 0; x < N; ++x)
        {
            const size_t i = row * size_t(N) + size_t(x);
            Coverage &c = out.texels[i];
            const glm::vec3 raw = TexelDirection(face, x, y, N);
            if (raw.y <= 0.0f)
                continue;
            float angle;
            TexelSize(raw, N, c.weight, angle);
            c.alpha = FaceBilinear(i, N, n, [&](size_t j) { return alpha[j]; });
        }
    });
    // The responses are worked out for the clouds of half the sky's cover.
    const float reference = CoverThresholds(out.texels, kBaseEdge)[kCoverSteps / 2];
    out.light.resize(size_t(6) * n * n);
    workers.run(size_t(6 * n), [&](size_t row) {
        const int face = int(row) / n, y = int(row) % n;
        for (int x = 0; x < n; ++x)
        {
            Texel c;
            c.alpha = alpha[row * n + size_t(x)];
            CumulusLight(clouds, TexelDirection(face, x, y, n), n, reference, c);
            out.light[row * n + size_t(x)] = c.response;
        }
    });
    return out;
}

Layer MakeDeck(ParallelFor &workers, glm::vec2 shift)
{
    const int size = kRainCloudSize;
    Field field;
    field.size = size;
    field.v.assign(size_t(6) * size_t(size) * size_t(size), 0.0f);
    workers.run(size_t(6 * size), [&](size_t row) {
        const int face = int(row) / size, y = int(row) % size;
        for (int x = 0; x < size; ++x)
        {
            const glm::vec3 raw = TexelDirection(face, x, y, size);
            const glm::vec3 v = glm::normalize(raw);
            // Below the horizon the layer's field continues from a little above it.
            const glm::vec3 up = glm::normalize(glm::vec3(v.x, std::max(v.y, 0.01f), v.z));
            const float angle = 2.0f / float(size) / std::sqrt(glm::dot(raw, raw));
            const float footprint = kCloudBase * angle / (up.y * up.y);
            field.v[row * size_t(size) + size_t(x)] = RainDensity(OnLayer(up, kCloudBase) - shift, footprint);
        }
    });
    return Whole(ForTexels(size, workers, [&](glm::vec3 raw) { return MarchDeck(field, raw, size); }), size);
}
} // namespace

CoverCut::Remap CoverCut::ForCover(float cover) const
{
    const float at = std::clamp(cover, 0.0f, 1.0f) * float(kCoverSteps);
    const int i = std::min(int(at), kCoverSteps - 1);
    const float t = glm::mix(threshold[size_t(i)], threshold[size_t(i + 1)], at - float(i));
    // Half opaque at the threshold.
    return {t - 0.5f * edge, 1.0f / edge};
}

GeneratedClouds GenerateClouds(CloudLayerSet layers, uint32_t seed, const std::array<glm::vec2, 3> &shift,
                               unsigned threads)
{
    ParallelFor workers(threads);
    GeneratedClouds out;
    const Pattern pattern(seed);
    if (layers[1])
    {
        const Layer cumulus = MakeCumulus(workers, pattern, shift[1]);
        out.base_cut = {CoverThresholds(cumulus.texels, kBaseEdge), kBaseEdge};
        out.base = Pack(cumulus, kCumulusPositive, kCumulusNegative, out.base_cut.ForCover(0.5f));
    }
    if (layers[0])
    {
        const Layer upper = MakeUpper(workers, pattern, shift[0]);
        out.upper_cut = {CoverThresholds(upper.texels, kUpperEdge), kUpperEdge};
        out.upper = Pack(upper, kCumulusPositive, kCumulusNegative, out.upper_cut.ForCover(0.5f));
    }
    if (layers[2])
        out.rain = Pack(MakeDeck(workers, shift[2]), kRainPositive, kRainNegative, {0.0f, 1.0f});
    return out;
}

} // namespace storm::fx
