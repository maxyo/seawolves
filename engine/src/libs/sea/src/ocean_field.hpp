// The sea's wave field: the spectrum's cascades transformed to heights and horizontal displacements. README.md.
#pragma once

#include "ocean_fft.hpp"
#include "ocean_spectrum.hpp"
#include "storm_glm.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace storm::sea::ocean
{
class Shore;

// One sample of a cascade: the height (y) and horizontal displacement (x, z) in metres of the grid point
// (x, y) * patch / size of the still water, and the whitecaps' foam there (0..1; SetFoam).
struct Displacement
{
    float dx = 0.0f, h = 0.0f, dz = 0.0f, foam = 0.0f;
};

// A cascade's slopes at a sample, per metre, by central differences of its displacement: the height's along x and z
// and the horizontal displacement's own (its Jacobian's diagonal less one). What the pixel stage shades with.
struct Slope
{
    float hx = 0.0f, hz = 0.0f, dxx = 0.0f, dzz = 0.0f;
};

// The pixel stage's slope texture of a cascade: per texel the displaced surface's slopes along x and z, as two half
// floats (RG16F), followed by every level of 2 x 2 averages down to one texel. A level so holds the mean slope of the
// samples it covers, which the shading takes for the normal.
int SlopeLevels(int size);
size_t SlopeLevelOffset(int size, int level); // in texels, into PackSlopeMoments' output
void PackSlopeMoments(const std::vector<Slope> &slopes, int size, std::vector<uint32_t> &out);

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

    // The spectra (BuildSea on the layout) and the still water's level.
    void SetSpectra(std::vector<CascadeSpectrum> spectra, float mean_level);
    // A weather change: from the spectra in use towards `target`, `Ease(weight)` between them (0 the old, 1 the new;
    // the draws are the same, only the spectrum's square root changes, so no wave jumps). At 1 the target stays.
    void EaseTo(std::vector<CascadeSpectrum> target, float mean_level);
    void Ease(float weight);
    bool Easing() const
    {
        return target_ != nullptr;
    }
    // Takes `other`'s spectra, change and weight (the same layout): the spectra are shared, not copied.
    void ShareSpectra(const Field &other);

    // Cascade `cascade` at `time` seconds of the sea's clock. Cascades are independent: one thread each, with its
    // own transform of the cascade's size.
    void UpdateCascade(size_t cascade, double time, InverseFft2d &transform);
    void Update(double time);

    const std::vector<Displacement> &Samples(size_t cascade) const
    {
        return samples_[cascade];
    }
    // The samples as the vertex shader's texture holds them: four half floats a sample (dx, h, dz, foam), exactly the
    // values Samples() holds (UpdateCascade and SetFoam round them so).
    const std::vector<uint64_t> &SampleHalves(size_t cascade) const
    {
        return sample_halves_[cascade];
    }
    const std::vector<Slope> &Slopes(size_t cascade) const
    {
        return slopes_[cascade];
    }
    float MeanLevel() const
    {
        return Mixed(mean_level_, target_mean_level_);
    }
    // Bounds of the surface's height (metres, the still level included) after the last update: the sums of each
    // cascade's lowest and highest sample.
    float Lowest() const;
    float Highest() const;

    // A cascade's foam per sample (ocean_foam.hpp), into its samples and their half floats' fourth channel.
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
    // One cascade's displacement of that point.
    glm::vec3 CascadeOffset(size_t cascade, float x, float z) const;
    SurfacePoint Point(float x, float z, size_t cascades) const;
    // The height of the surface over (x, z) and its unit normal: the displaced point that lands there.
    float Height(float x, float z, size_t cascades, glm::vec3 *normal = nullptr) const;

  private:
    void Sample(size_t cascade, float x, float z, SurfacePoint &sum) const;
    // The bilinear sample of a cascade at sample coordinates (u, v): its displacement and the change per sample.
    void Bilinear(size_t cascade, double u, double v, glm::vec3 &value, glm::vec3 &along_u, glm::vec3 &along_v) const;
    void SampleMain(float x, float z, SurfacePoint &sum) const;
    glm::vec2 StillPoint(float x, float z, size_t cascades) const;
    float Mixed(float from, float to) const
    {
        return target_ ? from + (to - from) * weight_ : from;
    }

    std::vector<Cascade> layout_;
    struct MainSampling
    {
        size_t cascade = 0;
        double strength = 0.0, cell = 0.0;
    };
    std::optional<MainSampling> main_sampling_;
    std::shared_ptr<const Shore> shore_;
    double time_ = 0.0; // of the last UpdateCascade: the shore's breaking waves run on it
    // Never changed once made: fields made from them on other threads share them.
    std::shared_ptr<const std::vector<CascadeSpectrum>> spectra_, target_;
    float mean_level_ = 0.0f;
    float target_mean_level_ = 0.0f, weight_ = 0.0f;
    std::vector<float> cascade_low_, cascade_high_; // per cascade, of the last update
    std::vector<std::vector<Displacement>> samples_;
    std::vector<std::vector<uint64_t>> sample_halves_;
    std::vector<std::vector<Slope>> slopes_;
    // Per cascade: h + i dx and dz in frequency, transformed in place.
    std::vector<std::array<FftBuffer, 2>> work_;
    std::vector<std::unique_ptr<InverseFft2d>> transforms_; // Update's, one per size
};
} // namespace storm::sea::ocean
