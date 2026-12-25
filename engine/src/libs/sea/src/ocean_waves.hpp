// A sea's spectra folded for the transform: what each frame turns by the clock. README.md.
#pragma once

#include "ocean_spectrum.hpp"

#include <vector>

namespace storm::sea::ocean
{
// A cascade's waves by the pairs the transform needs. The field is real, so the wave at -k is the conjugate of the one
// at k, and |k|, so the turn w t, is the same at (kx, +-ky): one turn a sample (kx, |ky|) of the plane's quarter makes
//   h(kx, +-ky) = (cos_re cos(w t) + sin_re sin(w t)) + i (cos_im cos(w t) + sin_im sin(w t)).
struct Waves
{
    enum Part
    {
        kCosRe,
        kCosIm,
        kSinRe,
        kSinIm,
        kParts
    };
    int half = 0; // samples along kx and along |ky|: half the cascade's size
    // The waves stand at kx, |ky| < band: what those outside it add up to is under the rounding of the transform's
    // floats.
    int band = 0;
    float choppiness = 0.0f;
    std::vector<float> omega;    // rad/s, by kx * half + |ky|
    std::vector<float> parts[2]; // at +ky and at -ky: the parts one after the other, each as omega

    const float *Row(int sign, Part part, int kx) const
    {
        return &parts[sign][(static_cast<size_t>(part) * half + kx) * half];
    }
};

struct SeaWaves
{
    std::vector<Waves> cascades;
    float mean_level = 0.0f;
};

// `spectrum` of `size` x `size` samples. Refuses one the transform cannot carry: waves of the sample frequencies
// -size / 2 (they have no opposite), or of unlike frequencies at (+-kx, +-ky).
Waves FoldSpectrum(const CascadeSpectrum &spectrum, int size);
SeaWaves FoldSea(const SeaSpectra &sea, const std::vector<Cascade> &layout);
// The waves `weight` of the way from `from` to `to`, at `from`'s frequencies.
Waves Between(const Waves &from, const Waves &to, float weight);
} // namespace storm::sea::ocean
