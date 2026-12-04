// The sea's directional wave spectrum and its cascades. README.md.
#pragma once

#include <array>
#include <complex>
#include <cstdint>
#include <optional>
#include <vector>

namespace storm::sea::ocean
{
inline constexpr float kGravity = 9.81f;

// A JONSWAP wave system: significant wave height (metres), peak wavelength (metres), the direction its waves travel
// (radians: (cos, sin) in world x, z) and the cos-2s spreading exponent s (larger: narrower).
struct WaveSystem
{
    float hs = 0.0f;
    float peak_wavelength = 0.0f;
    float direction = 0.0f;
    float spreading = 0.0f;
};

struct SeaState
{
    WaveSystem swell, wind;
    float choppiness = 0.0f; // horizontal displacement factor, 0..0.8
    float mean_level = 0.0f; // metres the still water stands above y = 0
};

// What a game's weather sets on the sea (Sea.Sea2.*, Sea.MaxSeaHeight) and the wind's travel direction in the
// convention of WaveSystem::direction.
struct Sea2Keys
{
    float amp1 = 0.0f, scale1 = 0.0f, amp2 = 0.0f, scale2 = 0.0f;
    float pos_shift = 0.0f;
    float max_sea_height = 0.0f;
    float wind_direction = 0.0f;
    bool operator==(const Sea2Keys &) const = default;
};

// The two Sea2 waves as a swell and a wind sea of the heights and lengths the game's frames gave them.
SeaState MapSea2(const Sea2Keys &keys);

// A square patch of size x size samples over `patch` metres, owning the wavenumbers k_low <= |k| < k_high.
struct Cascade
{
    int size = 0;
    float patch = 0.0f;
    float k_low = 0.0f, k_high = 0.0f;
};

// `count` cascades of `size` samples, largest patch first, their bands adjoining.
std::vector<Cascade> CascadeLayout(int count, int size);

// A cascade's spectrum at time 0: per sample (y * size + x, frequency index as InverseFft2d), the complex amplitude
// a(k) of the wave travelling along k and its angular frequency; and the cascade's horizontal displacement factor.
struct CascadeSpectrum
{
    std::vector<std::complex<float>> amplitude;
    std::vector<float> omega;
    float choppiness = 0.0f;
};

// Fixed Gaussian draws times the square root of the spectrum, normalised per system on the cascades' own samples so
// that the field's time-mean height variance is exactly (hs_swell^2 + hs_wind^2) / 16.
std::vector<CascadeSpectrum> BuildSpectrum(const SeaState &state, const std::vector<Cascade> &layout);

// The time-mean height variance (square metres) of the field these spectra make.
double HeightVariance(const std::vector<CascadeSpectrum> &spectra);

// A game's own FFT sea (Caribbean Legend 2.0's INI/FFTSettings.json "simulation"): per cascade, largest first
// (macro, main, micro), the patch it is made on in the game's simulation units, its clock's speed, height factor,
// stretch over the water and horizontal displacement factor; the wind the spectrum is made for (m/s).
struct FftCascade
{
    float size = 0.0f, speed = 0.0f, intensity = 0.0f, spatial_scale = 0.0f, choppiness = 0.0f;
    bool operator==(const FftCascade &) const = default;
};
// Its whitecaps (ocean_foam.hpp): foam made where the main cascade's Jacobian falls below `threshold` (over
// `softness`), `strength` x `source` of it, building up at `generation` and fading at `decay` per second; drawn above
// `cutoff`.
struct Whitecaps
{
    float threshold = 0.0f, softness = 0.0f, strength = 0.0f, source = 0.0f, generation = 0.0f, decay = 0.0f;
    float cutoff = 0.0f;
    bool operator==(const Whitecaps &) const = default;
};
struct FftSea
{
    std::array<FftCascade, 3> cascades;
    float wind_speed = 0.0f;
    // the main cascade's warp (sea_surface_gpu.hpp main_warp): metres of push over cells of `main_warp_cell` metres
    float main_warp_strength = 0.0f, main_warp_cell = 0.0f;
    std::optional<Whitecaps> whitecaps;
    bool operator==(const FftSea &) const = default;
};
// The cascade of an FFT settings' sea its whitecaps are made on (the main one).
inline constexpr size_t kFftMainCascade = 1;

// What the sea is made from: the weather's Sea2 keys, or, for a game that ships FFT settings, those settings with
// the weather's wind (speed in m/s, direction as WaveSystem::direction).
struct SeaInput
{
    Sea2Keys sea2;
    std::optional<FftSea> fft;
    float wind_speed = 0.0f;
    bool operator==(const SeaInput &other) const;
};

struct SeaSpectra
{
    std::vector<CascadeSpectrum> spectra;
    float mean_level = 0.0f;
};

// `count` cascades of `size` samples for this sea, largest patch first.
std::vector<Cascade> SeaLayout(const SeaInput &input, int count, int size);
SeaSpectra BuildSea(const SeaInput &input, const std::vector<Cascade> &layout);

// The FFT settings' height factor of a cascade at the weather's wind speed (m/s): how strong the wind lets each
// cascade's waves stand (FftSpectrum's strength). Exposed for the checks.
float FftCascadeStrength(size_t cascade, float wind_speed);
// The weather's wind speed (m/s) from which a cascade's strength no longer grows.
float FftCascadeFullWind(size_t cascade);
} // namespace storm::sea::ocean
