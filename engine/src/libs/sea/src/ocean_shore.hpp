// The waves near a place's shore (README.md "Shore"): what a game's FFT sea does to its field there, the same on the
// CPU (Field::Point) and in the vertex shader (sea_surface.sh, SEA_SHORE) from the same texels.
#pragma once

#include "sea_scene_shore.h"
#include "storm/scene_data/scene_data.hpp"
#include "storm_glm.h"

#include <optional>
#include <vector>

namespace storm::sea::ocean
{
struct SurfacePoint;

// The surf map's band where a point lies: the travel (metres seaward of the painted line), the band's shoreward
// direction over its width (per metre) and how much of the band is there (0..1).
struct SurfBand
{
    float travel = 0.0f;
    glm::vec2 inward{0.0f};
    float coverage = 0.0f;
};

class Shore
{
  public:
    // Texels per side of each of the shore's grids (that engine's 512 at texture multiplier 1).
    static constexpr int kGrid = 512;
    // The waves keep this share of their height on the painted line (that engine's shader constant).
    static constexpr float kFftMinimum = 0.21f;

    // `surf` rasterised as that engine's fft_shore_field.comp does (one band per stroke segment, the nearest band a
    // texel is inside of; the calm strips behind strokes that suppress waves), `land` as its distance to land for the
    // macro cascade's calm near the island, `floor` (triangles, three corners each) as the height of the highest
    // surface over each texel seen from above, as that engine maps a place's sea floor. Any may be absent.
    Shore(const scene_data::SurfMap *surf, const SceneLand *land, const std::vector<glm::vec3> *floor, float full_depth,
          std::optional<scene_data::FftIslandWaves> island);

    bool HasSurf() const
    {
        return surf_size_ > 0.0f;
    }
    bool HasLand() const
    {
        return land_texel_ > 0.0f;
    }
    bool HasFloor() const
    {
        return floor_texel_ > 0.0f;
    }

    // The macro cascade's share near the island: near_strength within the inner distance, 1 beyond the outer.
    float IslandWeight(float x, float z) const;
    SurfBand Band(float x, float z) const;
    // The share of the FFT waves over the band (from kFftMinimum on the line to 1 at the full depth).
    float FftWeight(const SurfBand &band) const;
    // 0 inside a calm strip (0.75 m in from its edges), 1 elsewhere.
    float WaveWeight(float x, float z) const;
    // The FFT field's displacement `sum` (the macro cascade already times IslandWeight) at the still point (x, z)
    // turned into the surface near the shore: times the band's FFT weight, plus the breaking waves of the profile at
    // the sea's clock `time`, calmed in the strips. The derivatives follow the displacement's factors (their own
    // change is left out) and the breaking waves' phase.
    void Apply(float x, float z, double time, SurfacePoint &sum) const;

    // The texture the vertex shader reads (RGBA32F, kGrid wide): rows 0.. the surf bands (premultiplied planes),
    // kGrid.. the calm strips, 2 kGrid.. (with land) the distance to land in .x (metres), then (with a floor) the sea
    // floor's height times its coverage in .x, the coverage (0 or 1) in .y.
    const std::vector<float> &Texels() const
    {
        return texels_;
    }
    int Rows() const
    {
        return (2 + HasLand() + HasFloor()) * kGrid;
    }
    // The vertex registers c11..c17 (sea_surface_gpu.hpp kShoreRegisters) for a mesh origin and the sea's clock.
    void Registers(double origin_x, double origin_z, double time, float out[7][4]) const;

  private:
    glm::vec4 Texel(int block, float tx, float tz) const;
    glm::vec4 Grid(int block, glm::vec2 offset, float size) const;
    void RasterFloor(const std::vector<glm::vec3> &floor, int block);

    std::vector<float> texels_;
    // surf: centre and side (metres; 0 none) of the bands' grid, the profile, whether a stroke suppresses waves
    glm::dvec2 surf_center_{0.0};
    float surf_size_ = 0.0f;
    scene_data::SurfProfile profile_{};
    float sea_blend_ = 0.0f, full_depth_ = 0.0f;
    bool calm_strips_ = false;
    // land: the grid's corner and texel side (metres; 0 none), the curve
    glm::dvec2 land_origin_{0.0};
    float land_texel_ = 0.0f;
    scene_data::FftIslandWaves island_{};
    // floor: the grid's corner and texel side (metres; 0 none)
    glm::dvec2 floor_origin_{0.0};
    float floor_texel_ = 0.0f;
};

// The phase offsets of the breaking waves' slow variation at a band grid's centre (that engine's surf_wave reads the
// world position; the shader reads offsets from the centre): dot(centre, k) of its two sets, wrapped.
glm::vec2 SurfVariationPhase(glm::dvec2 center);
} // namespace storm::sea::ocean
