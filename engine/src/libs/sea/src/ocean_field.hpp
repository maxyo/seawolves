// The sea's wave field: the spectrum's cascades transformed to heights and horizontal displacements. README.md.
#pragma once

#include "ocean_spectrum.hpp"
#include "ocean_synthesis.hpp"
#include "ocean_waves.hpp"
#include "sea_surface_gpu.hpp"
#include "storm_glm.h"

#include <memory>
#include <optional>
#include <vector>

namespace storm::sea::ocean
{
class Shore;

// The surface at a point of the still water: its displacement and that displacement's derivatives per metre along
// x and z, of the bilinear interpolation between samples (what the vertex shader computes from the same samples).
struct SurfacePoint
{
    glm::vec3 offset{0.0f};
    glm::vec3 along_x{0.0f}, along_z{0.0f};

    // The displaced surface's unit normal.
    glm::vec3 Normal() const;
};

class Field
{
  public:
    explicit Field(std::vector<Cascade> layout);

    const std::vector<Cascade> &Layout() const
    {
        return layout_;
    }

    // The waves (FoldSea on the layout: BuildSea's spectra) and the still water's level.
    void SetWaves(std::shared_ptr<const SeaWaves> waves);
    // A weather change: from the waves in use towards `target`, `Ease(weight)` between them (0 the old, 1 the new;
    // the draws are the same, only the spectrum's square root changes, so no wave jumps). At 1 the target stays.
    void EaseTo(std::shared_ptr<const SeaWaves> target);
    void Ease(float weight);
    bool Easing() const
    {
        return target_ != nullptr;
    }
    // Takes `other`'s waves, change and weight (the same layout): the waves are shared, not copied.
    void ShareWaves(const Field &other);

    // Cascade `cascade` at `time` seconds of the sea's clock, with the thread's transform of the cascade's size.
    void UpdateCascade(size_t cascade, double time, Synthesis &transform);
    void Update(double time);

    const std::vector<Displacement> &Samples(size_t cascade) const
    {
        return surfaces_[cascade].samples;
    }
    // The samples as the vertex shader's texture holds them, exactly the values Samples() holds, and the foam.
    const std::vector<Texel> &SampleHalves(size_t cascade) const
    {
        return surfaces_[cascade].texels;
    }
    // The cascade's slope texture with all its levels (SlopeLevelOffset).
    const std::vector<uint32_t> &SlopeMoments(size_t cascade) const
    {
        return surfaces_[cascade].slopes;
    }
    float MeanLevel() const
    {
        return target_ ? waves_->mean_level + (target_->mean_level - waves_->mean_level) * weight_ : waves_->mean_level;
    }
    // Bounds of the surface's height (metres, the still level included) after the last update: the sums of each
    // cascade's lowest and highest sample, a main cascade's by the weights of its two.
    float Lowest() const;
    float Highest() const;
    // The cascades from `first` on alone: how far at most they raise a point of the surface (metres).
    float HighestFrom(size_t first) const;
    // How far at most the surface moves a still point along x or z (metres).
    float Across() const;

    // A cascade's foam per sample (ocean_foam.hpp), into the fourth channel of its samples' half floats.
    void SetFoam(size_t cascade, const std::vector<float> &foam);

    // Cascade `cascade` sampled as a game's FFT settings' main cascade (sea_surface_gpu.hpp main_warp and the second
    // rotated sample): pushed by the warp of `strength` metres over cells of `cell` metres.
    void SetMainSampling(size_t cascade, float strength, float cell);

    // The sea's clock at the last update (seconds).
    double Time() const
    {
        return time_;
    }
    // The place's shore (ocean_shore.hpp) on this field's surface: Point, Offset and Height read it; null none.
    void SetShore(std::shared_ptr<const Shore> shore)
    {
        shore_ = std::move(shore);
    }

    // The first `cascades` cascades' displacement of the still water's point (x, z), bilinear between samples.
    glm::vec3 Offset(float x, float z, size_t cascades) const;
    SurfacePoint Point(float x, float z, size_t cascades) const;
    // The height of the surface over (x, z) and its unit normal: the displaced point that lands there.
    float Height(float x, float z, size_t cascades, glm::vec3 *normal = nullptr) const;

  private:
    // The sums over the cascades while they are read: vectors of four, as a sample is (the fourth is nothing).
    struct Sum
    {
        glm::vec4 offset{0.0f};
        glm::vec4 along_x{0.0f}, along_z{0.0f};
    };
    // The cell of the main cascade's warp the points before lay in.
    using Warp = std::optional<sea_gpu::WarpCell>;

    SurfacePoint Point(float x, float z, size_t cascades, Warp &warp) const;
    void Sample(size_t cascade, float x, float z, Warp &warp, Sum &sum) const;
    void SampleMain(float x, float z, Warp &warp, Sum &sum) const;
    // The extremes of the cascades from `first` on summed; `second` the weight a main cascade's second sample counts
    // with.
    float Bound(float CascadeSurface::*extreme, float second, size_t first = 0) const;
    // The bilinear sample of a cascade at sample coordinates (u, v): its displacement and the change per sample.
    Sum Bilinear(size_t cascade, double u, double v) const;

    std::vector<Cascade> layout_;
    struct MainSampling
    {
        size_t cascade = 0;
        double strength = 0.0, per_cell = 0.0; // metres, cells per metre
    };
    std::optional<MainSampling> main_sampling_;
    std::shared_ptr<const Shore> shore_;
    double time_ = 0.0; // of the last UpdateCascade: the shore's breaking waves run on it
    // Never changed once made: fields made from them on other threads share them.
    std::shared_ptr<const SeaWaves> waves_, target_;
    float weight_ = 0.0f;
    std::vector<CascadeSurface> surfaces_;
    std::vector<std::unique_ptr<Synthesis>> transforms_; // Update's, one per size
};
} // namespace storm::sea::ocean
