#include "ocean_waves.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace storm::sea::ocean
{
namespace
{
// The smallest square of frequencies outside which the waves' amplitudes add up to less than a float's rounding of
// all of them together.
int Band(const CascadeSpectrum &spectrum, int size)
{
    const int half = size / 2;
    std::vector<double> ring(half, 0.0); // the amplitudes at max(|kx|, |ky|)
    double all = 0.0;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
        {
            const double a = std::abs(std::complex<double>(spectrum.amplitude[static_cast<size_t>(y) * size + x]));
            const int kx = std::min(x, size - x), ky = std::min(y, size - y);
            if (a == 0.0 || (kx == 0 && ky == 0))
                continue; // no wave, or no wave length: the still level is not the transform's
            if (kx == half || ky == half)
                throw std::invalid_argument("sea: a spectrum with a wave of two samples");
            ring[std::max(kx, ky)] += a;
            all += a;
        }
    int band = half;
    for (double outside = 0.0; band > 0; band--)
        if ((outside += ring[band - 1]) > all * std::numeric_limits<float>::epsilon())
            break;
    return band;
}
} // namespace

Waves FoldSpectrum(const CascadeSpectrum &spectrum, int size)
{
    const size_t count = static_cast<size_t>(size) * size;
    if (spectrum.amplitude.size() != count || spectrum.omega.size() != count)
        throw std::invalid_argument("sea: a spectrum of another size");
    Waves waves;
    const int half = waves.half = size / 2;
    waves.band = Band(spectrum, size);
    waves.choppiness = spectrum.choppiness;
    waves.omega.assign(static_cast<size_t>(half) * half, 0.0f);
    for (std::vector<float> &part : waves.parts)
        part.assign(waves.omega.size() * Waves::kParts, 0.0f);
    for (int kx = 0; kx < half; kx++)
        for (int ky = 0; ky < half; ky++)
        {
            if (kx == 0 && ky == 0)
                continue;
            const size_t i = static_cast<size_t>(kx) * half + ky;
            for (const int sign : {0, 1})
            {
                const int y = sign ? (size - ky) % size : ky;
                const size_t at = static_cast<size_t>(y) * size + kx,
                             opposite = static_cast<size_t>((size - y) % size) * size + (size - kx) % size;
                // a e^(-i w t) + conj(a' e^(-i w t)), a' the opposite wave's amplitude.
                const std::complex<float> a = spectrum.amplitude[at], b = std::conj(spectrum.amplitude[opposite]);
                if (sign == 0)
                    waves.omega[i] = spectrum.omega[at];
                if ((a != 0.0f && spectrum.omega[at] != waves.omega[i]) ||
                    (b != 0.0f && spectrum.omega[opposite] != waves.omega[i]))
                    throw std::invalid_argument("sea: a spectrum whose waves of one length differ in frequency");
                float *parts = &waves.parts[sign][i];
                parts[waves.omega.size() * Waves::kCosRe] = a.real() + b.real();
                parts[waves.omega.size() * Waves::kCosIm] = a.imag() + b.imag();
                parts[waves.omega.size() * Waves::kSinRe] = a.imag() - b.imag();
                parts[waves.omega.size() * Waves::kSinIm] = b.real() - a.real();
            }
        }
    return waves;
}

SeaWaves FoldSea(const SeaSpectra &sea, const std::vector<Cascade> &layout)
{
    if (sea.spectra.size() != layout.size())
        throw std::invalid_argument("sea: spectra for another layout");
    SeaWaves out;
    out.mean_level = sea.mean_level;
    for (size_t c = 0; c < layout.size(); c++)
        out.cascades.push_back(FoldSpectrum(sea.spectra[c], layout[c].size));
    return out;
}

Waves Between(const Waves &from, const Waves &to, float weight)
{
    Waves out = from;
    out.band = std::max(from.band, to.band);
    out.choppiness += (to.choppiness - from.choppiness) * weight;
    for (const int sign : {0, 1})
        for (size_t i = 0; i < out.parts[sign].size(); i++)
            out.parts[sign][i] += (to.parts[sign][i] - from.parts[sign][i]) * weight;
    return out;
}
} // namespace storm::sea::ocean
