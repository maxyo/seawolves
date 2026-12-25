// The sea's surface on the GPU (shaders/include/sea_surface.sh): what SEA::WaveXZ reads on the CPU, from the same
// samples (src/libs/sea/src/ocean_field.hpp, Field::Point).
//
// The mesh is a flat grid of points of the still water (SEA rebuilds it only when its blocks change); the vertex shader
// moves each point by the wave field's displacement, the sum over the cascades of the bilinear sample of each, and
// takes the displaced surface's normal from the same samples' derivatives. The field is one 2D RGBA16F texture read
// with texelFetch at the vertex texture unit of the skinned draws' bone palettes: the cascades stacked, cascade c in
// rows c * size .. (c + 1) * size - 1, a texel the sample's (dx, h, dz, foam) as Field::SampleHalves holds it.
#pragma once

#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>

namespace sea_gpu
{
inline constexpr int32_t kMaxCascades = 3;
// The pixel stages of the cascades' mean slopes (one 2D RG16F texture each, mipmapped: ocean_synthesis.hpp
// CascadeSurface).
inline constexpr uint32_t kSlopeStage = 4;

// Vertex constant registers of the surface (c4..c10: free in every sea vertex port).
inline constexpr uint32_t kFirstRegister = 4;
inline constexpr uint32_t kRegisters = 7;
//   c4..c6  cascade 0..2 (cascade_register): x samples per metre, yz the sample coordinate of the mesh's origin
//           (wrapped to one period), w the cascade's first row in the texture, -1 for a cascade the field has not
//   c7      xy the mesh's origin minus the sea's vertex offset (x, z: the drawn positions are near the camera), z the
//           still water's level (Field::MeanLevel), w 0
//   c8      xy the camera minus the mesh's origin (x, z), z the sea's reach squared (beyond it the sea is flat at the
//           still level, as SEA::WaveXZ returns), w the source of the vertices: 1 the shader displaces the flat grid,
//           0 the CPU wrote them displaced (position and normal; SEA's path until the self-check passed)
//   c9, c10 the main cascade's sampling (main_sampling_registers; all 0: sampled as the others)
// The shore's registers (c11..c17, the sea port only: sea_surface.sh with SEA_SHORE; ocean_shore.hpp Shore::Registers)
// and its texels at D3DVERTEXTEXTURESAMPLER1 (RGBA32F, Shore::kGrid wide, Shore::Texels):
//   c11  xy the surf bands' grid centre minus the mesh's origin, z its side (metres; 0: no surf), w the sea blend
//   c12  the breaking waves' height, spacing, speed, steepness (the surf map's profile)
//   c13  x the sea's clock (seconds), y the profile's variation, zw its two trains' phases at the grid's centre
//   c14  x the waves' share on the painted line, y the band depth of full waves, z 1: calm strips in rows kGrid..,
//        w the breakers' greatest shoreward push (metres) that keeps their face from folding over
//   c15  xy the land distance grid's corner minus the mesh's origin, z its texel (metres; 0: no land)
//   c16  the macro cascade near the island: near strength, inner and outer distance, curve
//   c17  xy the sea floor grid's corner minus the mesh's origin, z its texel (metres; 0: no floor), w its block
inline constexpr uint32_t kShoreFirstRegister = 11;
inline constexpr uint32_t kShoreRegisters = 7;
// The sea port's world * view * projection (transposed, c18..c21) and camera minus the sea's vertex offset (c22).
inline constexpr uint32_t kSeaWvpRegister = 18;
inline constexpr uint32_t kSeaCameraRegister = 22;
inline constexpr float kSurfaceGpu = 1.0f;
inline constexpr float kSurfaceCpu = 0.0f;

// A cascade's register: the sample coordinate of the origin (x, z, metres) wrapped to one period of the cascade in
// double, so the shader's numbers stay small and land on the same samples as the CPU's world positions.
inline void cascade_register(double originX, double originZ, int32_t size, float patch, int32_t cascade, float out[4])
{
    const double perMetre = static_cast<double>(size) / patch;
    const auto wrap = [&](double v) {
        const double t = v * perMetre;
        return static_cast<float>(t - std::floor(t / size) * size);
    };
    out[0] = static_cast<float>(perMetre);
    out[1] = wrap(originX);
    out[2] = wrap(originZ);
    out[3] = static_cast<float>(cascade * size);
}

inline void absent_cascade(float out[4])
{
    out[0] = out[1] = out[2] = 0.0f;
    out[3] = -1.0f;
}

// The main cascade of a game's FFT settings is sampled twice (Caribbean Legend 2.0's engine constants): once where
// the water is pushed by a smooth noise of the settings' warp strength over cells of their warp size, and again,
// rotated 28 degrees, scaled 0.83 and offset (0.371, 0.683) patches, its displacement turned back; the two weighted
// normalize(0.55, 0.45). Its patch no longer repeats visibly. The foam mixes the two reads 0.45.
inline constexpr double kSecondaryAngle = 28.0 * std::numbers::pi / 180.0;
inline constexpr double kSecondaryScale = 0.83;
inline constexpr double kSecondaryOffset[2] = {0.371, 0.683};
inline constexpr double kSecondaryMix = 0.45;
inline double primary_weight()
{
    return (1.0 - kSecondaryMix) / std::hypot(1.0 - kSecondaryMix, kSecondaryMix);
}
inline double secondary_weight()
{
    return kSecondaryMix / std::hypot(1.0 - kSecondaryMix, kSecondaryMix);
}

// The warp noise's value at an integer cell: two numbers in -1..1 from an integer hash (sea_noise.sh seaCellBits:
// two odd multipliers, then the lowbias32 mix).
inline void warp_hash(int64_t cellX, int64_t cellZ, double out[2])
{
    const auto x = static_cast<uint32_t>(static_cast<int32_t>(cellX));
    const auto z = static_cast<uint32_t>(static_cast<int32_t>(cellZ));
    const uint32_t seed = (x * 1597334677u) ^ (z * 3812015801u);
    uint32_t v[2] = {seed, seed ^ 0x9e3779b9u};
    for (uint32_t &value : v)
    {
        value ^= value >> 16u;
        value *= 0x7feb352du;
        value ^= value >> 15u;
        value *= 0x846ca68bu;
        value ^= value >> 16u;
        out[&value - v] = static_cast<double>(value >> 8u) * (2.0 / 16777215.0) - 1.0;
    }
}

// A cell of the warp's noise and its corners' values: (x, z), (x + 1, z), (x, z + 1), (x + 1, z + 1).
struct WarpCell
{
    int64_t x = 0, z = 0;
    double corners[4][2];
};

inline WarpCell warp_cell(int64_t x, int64_t z)
{
    WarpCell cell{x, z, {}};
    for (int i = 0; i < 4; i++)
        warp_hash(x + (i & 1), z + (i >> 1), cell.corners[i]);
    return cell;
}

inline int64_t whole(double v)
{
    const auto i = static_cast<int64_t>(v);
    return i - (v < static_cast<double>(i));
}

// The push of the world point (x, z) in metres and its derivatives: `along_x` the push's change per metre along x,
// `along_z` along z (quintic blend of the four cells' values). `held` is the cell of the point read before, if any:
// points read one after another mostly share it.
inline void main_warp(double x, double z, double strength, double per_cell, std::optional<WarpCell> &held,
                      double push[2], double along_x[2], double along_z[2])
{
    const double nx = x * per_cell, nz = z * per_cell;
    const int64_t cx = whole(nx), cz = whole(nz);
    if (!held || held->x != cx || held->z != cz)
        held = warp_cell(cx, cz);
    const double lx = nx - static_cast<double>(cx), lz = nz - static_cast<double>(cz);
    const auto blend = [](double t) { return t * t * t * (t * (t * 6.0 - 15.0) + 10.0); };
    const auto slope = [](double t) { return 30.0 * t * t * (t - 1.0) * (t - 1.0); };
    const double bx = blend(lx), bz = blend(lz), sx = slope(lx) * strength * per_cell,
                 sz = slope(lz) * strength * per_cell;
    const auto &n = held->corners;
    for (int i = 0; i < 2; i++)
    {
        const double near = n[1][i] - n[0][i], far = n[3][i] - n[2][i];
        const double low = n[0][i] + near * bx, high = n[2][i] + far * bx;
        push[i] = (low + (high - low) * bz) * strength;
        along_x[i] = (near + (far - near) * bz) * sx;
        along_z[i] = (high - low) * sz;
    }
}

// The main cascade's sampling registers (c9, c10) for a mesh origin (x, z, metres): c9 x the warp's strength (metres),
// y 1 / its cell size (0: no second sample, no warp), zw the second sample's coordinate of the origin (samples,
// wrapped); c10 xy the cell holding the origin, zw the origin's place in it (0..1).
inline void main_sampling_registers(double originX, double originZ, int32_t size, float patch, double strength,
                                    double cell, float c9[4], float c10[4])
{
    const double perMetre = static_cast<double>(size) / patch;
    const double c = std::cos(kSecondaryAngle) * kSecondaryScale, s = std::sin(kSecondaryAngle) * kSecondaryScale;
    const double u = originX * perMetre, v = originZ * perMetre;
    const auto wrap = [&](double t) { return static_cast<float>(t - std::floor(t / size) * size); };
    c9[0] = static_cast<float>(strength);
    c9[1] = static_cast<float>(1.0 / cell);
    c9[2] = wrap(c * u - s * v + kSecondaryOffset[0] * size);
    c9[3] = wrap(s * u + c * v + kSecondaryOffset[1] * size);
    const double nx = originX / cell, nz = originZ / cell;
    c10[0] = static_cast<float>(std::floor(nx));
    c10[1] = static_cast<float>(std::floor(nz));
    c10[2] = static_cast<float>(nx - std::floor(nx));
    c10[3] = static_cast<float>(nz - std::floor(nz));
}
} // namespace sea_gpu
