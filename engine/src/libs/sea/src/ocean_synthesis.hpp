// One cascade's waves at a time, transformed to the samples and slopes the sea is drawn and read with. README.md.
#pragma once

#include "ocean_fft.hpp"
#include "ocean_waves.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace storm::sea::ocean
{
// One sample of a cascade: the height (y) and horizontal displacement (x, z) in metres of the grid point
// (x, y) * patch / size of the still water.
struct Displacement
{
    float dx = 0.0f, h = 0.0f, dz = 0.0f;
    float unused = 0.0f; // four floats: a sample is one vector load
};

// The sample as the vertex shader's texture holds it (RGBA16F): the same values in half floats, and the whitecaps' foam
// there (0..1). Two to a number, as storm::PackHalves packs them.
struct Texel
{
    uint32_t dx_h = 0, dz_foam = 0;
};

// The pixel stage's slope texture of a cascade: per texel the displaced surface's slopes along x and z, as two half
// floats (RG16F), followed by every level of 2 x 2 averages down to one texel. A level so holds the mean slope of the
// samples it covers, which the shading takes for the normal.
int SlopeLevels(int size);
size_t SlopeLevelOffset(int size, int level); // in texels, into the levels one after the other

// What a cascade's transform makes, size x size samples row by row.
struct CascadeSurface
{
    std::vector<Displacement> samples;
    std::vector<Texel> texels;
    std::vector<uint32_t> slopes;        // every level of the slope texture
    float lowest = 0.0f, highest = 0.0f; // of the samples' heights, 0 included
    float across = 0.0f;                 // the farthest a sample moves its point along x or z
    bool still = true;                   // no wave in it: all of the above is 0
};

// The transform of cascades of one size. One per thread: it works in its own buffers.
class Synthesis
{
  public:
    explicit Synthesis(int size);

    int Size() const
    {
        return fft_.Size();
    }
    // The waves `from` at `time` seconds of the sea's clock over a patch of `patch` metres, into `out` (its texels
    // without foam). During a change `to`: `weight` of the way towards it, at `from`'s frequencies.
    void Run(const Waves &from, const Waves *to, float weight, double time, float patch, CascadeSurface &out);

  private:
    void Turn(const Waves &from, const Waves *to, float weight, double time, int band);
    void Sum(CascadeSurface &out);
    void Pack(CascadeSurface &out) const;
    void Slopes(float patch, std::vector<uint32_t> &out);

    InverseFft fft_;
    // k's direction (kx, |ky|) / |k| by kx * size / 2 + |ky|.
    std::vector<float> along_x_, along_z_;
    // Columns ky by the lanes and rows kx: the coefficients of h + i dx at ky and at -ky, and of dz at ky.
    std::vector<FftRow> ahead_, behind_, across_;
    // Transformed along kx: columns x by the lanes and rows ky, size of these after each kLanes columns; dz has half as
    // many columns, x the real part and x + size / 2 the imaginary one.
    std::vector<FftRow> height_columns_, across_columns_;
    // The texels' two numbers, and the floats dx, h and dz they hold.
    std::array<std::vector<uint32_t>, 2> halves_;
    std::array<std::vector<float>, 3> planes_;
    std::array<std::vector<float>, 2> level_, next_;
};
} // namespace storm::sea::ocean
