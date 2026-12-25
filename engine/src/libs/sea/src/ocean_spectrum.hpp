// The sea's wave spectrum and its cascades. README.md.
#pragma once

#include <array>
#include <complex>
#include <cstdint>
#include <optional>
#include <vector>

namespace storm::sea::ocean
{
inline constexpr float kGravity = 9.81f;

// A square patch of size x size samples over `patch` metres.
struct Cascade
{
    int size = 0;
    float patch = 0.0f;
};

// A cascade's spectrum at time 0: per sample (y * size + x, frequency index as InverseFft along each axis), the complex
// amplitude a(k) of the wave travelling along k and its angular frequency; and the cascade's horizontal displacement
// factor.
struct CascadeSpectrum
{
    std::vector<std::complex<float>> amplitude;
    std::vector<float> omega;
    float choppiness = 0.0f;
};

// The time-mean height variance (square metres) of the field these spectra make.
double HeightVariance(const std::vector<CascadeSpectrum> &spectra);

// The FFT sea's settings ("simulation" of a game's INI/FFTSettings.json or the engine's default): per cascade, largest
// first (macro, main, micro), the patch it is made on in the game's simulation units, its clock's speed, height factor,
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
// A storm's whitecaps: as the script waves' significant height grows from `from_height` to `to_height` metres, the
// whitecaps' threshold and strength rise to these (ScriptWhitecaps).
struct StormWhitecaps
{
    float from_height = 0.0f, to_height = 0.0f, threshold = 0.0f, strength = 0.0f;
    bool operator==(const StormWhitecaps &) const = default;
};
struct FftSea
{
    std::array<FftCascade, 3> cascades;
    float wind_speed = 0.0f;
    // the main cascade's warp (sea_surface_gpu.hpp main_warp): metres of push over cells of `main_warp_cell` metres
    float main_warp_strength = 0.0f, main_warp_cell = 0.0f;
    std::optional<Whitecaps> whitecaps;
    // the height follows the weather's script waves (ScriptWaves) instead of the wind alone
    bool script_wave_heights = false;
    // with them and whitecaps, a storm's whitecaps
    std::optional<StormWhitecaps> script_storm_whitecaps;
    bool operator==(const FftSea &) const = default;
};
// The cascade the whitecaps are made on (the main one).
inline constexpr size_t kFftMainCascade = 1;

// The weather's Sea2 wave heights (Sea.Sea2.Amp1, Amp2) under its cap (Sea.MaxSeaHeight): the old height frames'
// amplitudes the scripts set per weather, near land and while boarding; and the first wave's scale (Sea.Sea2.Scale1:
// its frames tiled every 128 / Scale1 metres), which sets the long waves' length; 0 when the scripts gave none.
struct ScriptWaves
{
    float amp1 = 0.0f, amp2 = 0.0f, max_sea_height = 0.0f, scale1 = 0.0f;
    bool operator==(const ScriptWaves &) const = default;
};

// What the sea is made from: the settings' sea (a game's INI/FFTSettings.json or the engine's default), the weather's
// wind (speed in m/s; direction in radians, the waves travelling along (cos, sin) in world x, z), for settings whose
// height follows them the script waves, and whether the place is a location, whose water the long waves do not reach
// (README.md "A location's sea").
struct SeaInput
{
    FftSea fft;
    ScriptWaves script;
    float wind_speed = 0.0f;
    float wind_direction = 0.0f;
    bool in_location = false;
    // The long waves of the largest cascade stand: not in a location, unless the scripts' cap holds its height.
    bool LongWaves() const;
    bool operator==(const SeaInput &other) const;
};

// A sea of script waves: the significant heights (metres) of its long waves (the first script wave: the scripts pair
// it with long wave lengths, a swell) and of its short ones (the second: the chop), and how far its still level stands
// above y = 0. The height frames' amplitude had a standard deviation of 0.090 and a mean of 0.320 per unit of Amp
// (measured over all 64 frames of the old sea's set); the two waves are independent and share the cap.
struct ScriptSea
{
    float hs_long = 0.0f, hs_short = 0.0f, mean_level = 0.0f;
    // the whole sea's significant height
    float Hs() const;
};
ScriptSea MapScriptWaves(const ScriptWaves &waves);
// The sea's whitecaps: the settings', raised by their storm's as the script waves grow (with script wave heights).
std::optional<Whitecaps> ScriptWhitecaps(const SeaInput &input);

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
