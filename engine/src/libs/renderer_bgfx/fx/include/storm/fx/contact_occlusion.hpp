// The contact occlusion of a place outdoors: how much light still things take from each other where they stand together
// (under and between crates, at the foot of a wall). Fine samples only in the cells of the place's grid that need them,
// near where one walks. Design: fx/README.md, "Contact occlusion".
#pragma once

#include "storm/fx/ao_volume.hpp"
#include "storm/fx/sun_fit.hpp"
#include "storm/fx/visibility.hpp"

#include <storm_glm.h>

#include <cstdint>
#include <span>
#include <vector>

namespace storm::fx
{

inline constexpr float kContactCell = 0.25f; // metres between the samples, about: half a crate's shadowed foot
// Caribbean Legend's screen-space occlusion, which is what its towns have: an occluder counts less with its distance
// over the last 88 % of this reach (0.535 m x 1.68), and the light is the visible share to the power 1.5.
inline constexpr float kContactReach = 0.9f;
inline constexpr float kContactFalloff = 0.88f;
inline constexpr float kContactPower = 1.5f;
inline constexpr int kContactRays = 32; // per sample, over the sphere
// The samples' most memory: a place that needs more takes them farther apart, as does one whose bricks would make the
// probes' texture higher than kProbeMaxSide.
inline constexpr size_t kContactBytes = 4u << 20;

struct ContactOcclusion
{
    int side = 0; // steps between samples along an edge of a grid cell (0: none)
    // How much of a lobe a surface's own plane takes at the distance it is read from (one step): an open surface is
    // told from it whatever its slope (Open).
    float own = 0.0f;
    std::vector<uint16_t> brick; // per cell of the grid: the number of its samples' brick, from 1; 0: nothing occludes
    std::vector<uint8_t> lobes;  // per brick (side + 1)^3 samples from corner to corner, x fastest; kAoLobes each

    bool Empty() const
    {
        return side == 0;
    }
    size_t SamplesPerBrick() const
    {
        const size_t edge = static_cast<size_t>(side) + 1;
        return edge * edge * edge;
    }
    // How the bricks stand over the grid's two slabs in the probes' texture (src/effects/visibility.hpp, ffContact):
    // along x, then along z, then up.
    struct Stack
    {
        size_t across = 0, deep = 0, rows = 0;
    };
    Stack StackOf(size_t bricks, const VisibilityVolume &grid) const
    {
        const size_t edge = static_cast<size_t>(side) + 1, across = grid.size[0] / edge, deep = grid.size[2] / edge;
        if (across * deep == 0)
            return {};
        return {across, deep, (bricks + across * deep - 1) / (across * deep) * edge};
    }
    size_t Bricks() const
    {
        return Empty() ? 0 : lobes.size() / (SamplesPerBrick() * kAoLobes);
    }
    // What a surface at `world` with the unit `normal` keeps of its light, 0..1 (the shader's ffContact does the same).
    // `grid`: the grid the bricks belong to.
    float Light(const VisibilityVolume &grid, const glm::vec3 &world, const glm::vec3 &normal) const;
};

struct ContactStats
{
    uint64_t rays = 0;
    double cpu_ms = 0.0;
    size_t refused = 0; // the bricks of a place too large for them at any spacing (it then has none)
};

// `ground`: where one walks, three corners a triangle. Empty result: no still things meet there.
ContactOcclusion BakeContactOcclusion(const Occluders &occluders, std::span<const glm::vec3> positions,
                                      std::span<const uint32_t> indices, std::span<const glm::vec3> ground,
                                      const VisibilityVolume &grid, unsigned threads, ContactStats &stats);

} // namespace storm::fx
