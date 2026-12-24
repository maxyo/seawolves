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
    // Texels per side of each of the shore's grids.
    static constexpr int kGrid = 512;
    // The waves keep this share of their height on the painted line.
    static constexpr float kFftMinimum = 0.21f;

    // `surf` rasterised as one band per stroke segment, the nearest band a
    // texel is inside of; the calm strips behind strokes that suppress waves), `land` as its distance to land for the
    // macro cascade's calm near the island, `floor` (triangles, three corners each) as the height of the highest
    // surface over each texel seen from above. Any may be absent.
    // `ground` (triangles, three corners each) as the ground the swash runs up (Ground); may be absent too.
    Shore(const scene_data::SurfMap *surf, const SceneLand *land, const std::vector<glm::vec3> *floor, float full_depth,
          std::optional<scene_data::FftIslandWaves> island, const std::vector<glm::vec3> *ground = nullptr);

    bool HasSurf() const
    {
        return surf_size_ > 0.0f;
    }
    // The breakers' height (metres); 0 without a surf map.
    float SurfHeight() const
    {
        return HasSurf() ? profile_.height : 0.0f;
    }
    bool HasLand() const
    {
        return land_texel_ > 0.0f;
    }
    bool HasFloor() const
    {
        return floor_texel_ > 0.0f;
    }

    // The shore's ground seen from above, as Caribbean Legend's swash takes it: kGrid x kGrid heights (rows along z)
    // over a square centred on the triangles' extent, its side the extent plus 2 m or 2.5 %, whichever is more, each
    // texel the height of the highest triangle over its centre or kNoGround where none is.
    struct GroundGrid
    {
        static constexpr float kNoGround = -65504.0f; // the lowest half float
        glm::dvec2 origin{0.0};                       // the square's smallest corner (world x, z)
        float side = 0.0f;                            // metres
        std::vector<float> heights;                   // kGrid x kGrid
    };
    bool HasGround() const
    {
        return ground_.side > 0.0f;
    }
    const GroundGrid &Ground() const
    {
        return ground_;
    }
    // Whether the ground may hold a height between `low` and `high` within `reach` metres of `at` (world x, z), by the
    // least and greatest height of its blocks of kGroundBlock texels: never missed, sometimes a false yes.
    bool GroundWithin(glm::dvec2 at, float reach, float low, float high) const;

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
    static constexpr int kGroundBlock = 16;
    void RasterGround(const std::vector<glm::vec3> &ground);

    std::vector<float> texels_;
    // surf: centre and side (metres; 0 none) of the bands' grid, the profile, whether a stroke suppresses waves
    glm::dvec2 surf_center_{0.0};
    float surf_size_ = 0.0f;
    scene_data::SurfProfile profile_{};
    float sea_blend_ = 0.0f, full_depth_ = 0.0f;
    float fold_push_ = 0.0f; // the breakers' greatest shoreward push that keeps their face from folding (metres)
    bool calm_strips_ = false;
    // land: the grid's corner and texel side (metres; 0 none), the curve
    glm::dvec2 land_origin_{0.0};
    float land_texel_ = 0.0f;
    scene_data::FftIslandWaves island_{};
    // floor: the grid's corner and texel side (metres; 0 none)
    glm::dvec2 floor_origin_{0.0};
    float floor_texel_ = 0.0f;
    GroundGrid ground_;
    std::vector<glm::vec2> ground_blocks_; // each block's least and greatest height; least > greatest: no ground
};

// The phases of the breakers' two variation trains at `point` (wrapped): the trains are fixed to the world, the shader
// measures from the band grid's centre.
glm::vec2 SurfTrainPhases(glm::dvec2 point);
} // namespace storm::sea::ocean
