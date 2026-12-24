#include "ocean_spectrum.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string>

namespace storm::sea::ocean
{
namespace
{
// The old height frames per unit of Amp (128 x 128 texels each): the amplitude's standard deviation 0.090 and mean
// 0.320, measured over all 64 frames of the set; four standard deviations make the significant height.
constexpr float kHsPerAmp = 4.0f * 0.090f;
constexpr float kMeanPerAmp = 0.320f;
// Their energy peaked at 4 to 8 waves per frame of 128 texels, which the first wave tiled every 128 / Scale1 metres:
// the long waves peak at kFrameTexels / (kWavesPerTile * Scale1) metres (a storm's 0.07 to 0.09: 280 to 370 m).
constexpr float kFrameTexels = 128.0f;
constexpr float kWavesPerTile = 5.0f;
// The long waves are a swell: JONSWAP's mean peak enhancement (Hasselmann et al. 1973) and a swell's narrow cos-2s
// spreading (Horvath 2015's range of exponents).
constexpr double kGamma = 3.3;
constexpr double kSwellSpreading = 16.0;

// JONSWAP in angular frequency without its constant factor (the swell is scaled to its height afterwards).
double Jonswap(double omega, double peak)
{
    const double sigma = omega <= peak ? 0.07 : 0.09;
    const double r = std::exp(-(omega - peak) * (omega - peak) / (2.0 * sigma * sigma * peak * peak));
    return std::pow(omega, -5.0) * std::exp(-1.25 * std::pow(peak / omega, 4.0)) * std::pow(kGamma, r);
}

uint64_t SplitMix(uint64_t x)
{
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

// A complex Gaussian draw of unit mean square for sample (x, y) of cascade c: the same on every run and platform.
std::complex<double> Draw(size_t cascade, int x, int y)
{
    const uint64_t key = SplitMix((cascade << 40) ^ (static_cast<uint64_t>(x) << 20) ^ static_cast<uint64_t>(y));
    const double u1 = (static_cast<double>(key >> 11) + 1.0) / 9007199254740992.0; // (0, 1]
    const double u2 = static_cast<double>(SplitMix(key) >> 11) / 9007199254740992.0;
    const double radius = std::sqrt(-std::log(u1)); // Box-Muller with each part's variance 1/2
    return std::polar(radius, 2.0 * std::numbers::pi * u2);
}

int Signed(int index, int size)
{
    return index < size / 2 ? index : index - size;
}

// The FFT sea's numbers beside its settings: per cascade (macro, main, micro) and for the whole sea.
// Simulation units per metre of the settings' cascade sizes, and the height factor over them.
constexpr float kFftWorldScale = 0.06f;
constexpr float kFftDisplacement = 700.0f;
constexpr float kFftStrength = 1.3f;
// The weather's wind of 7 m/s lets the waves stand weakest, of 18 m/s strongest.
constexpr float kFftCalmWind = 7.0f, kFftFullWind = 18.0f;
// A strength curve: smoothstep between two wind strengths (0..1), raised to a power, from one factor to another.
struct StrengthCurve
{
    float from_wind, to_wind, low, high, power;
};
// Per cascade: the Phillips spectrum's amplitude; how much the waves keep to the wind's line (0 all directions alike,
// 1 cos^2) and how much of those running against the wind stays; the shortest and longest waves kept (settings
// units; 0 none); the turn of the cascade's wind (radians); the strength curve; the transform size the game's heights
// are scaled for (its texture of the cascade at textureMultiplier 1).
struct FftCascadeEngine
{
    float amplitude, alignment, opposite, short_cutoff, long_cutoff, turn;
    StrengthCurve strength;
    int reference_size;
};
constexpr FftCascadeEngine kFftEngine[3] = {
    {0.006f, 1.0f, 0.0f, 256.0f, 0.0f, -0.1396f, {0.2727f, 1.0f, 0.33f, 1.0f, 1.0f}, 128},
    {0.006f, 0.3f, 0.11f, 2.0f, 256.0f, 0.0f, {0.0f, 0.5f, 0.6f, 1.0f, 1.0f}, 256},
    {0.02f, 0.45f, 0.25f, 2.7f, 16.0f, 0.2094f, {0.0f, 0.13f, 1.0f, 1.0f, 1.55f}, 128},
};

float Curve(const StrengthCurve &curve, float wind)
{
    const float t = std::clamp((wind - curve.from_wind) / (curve.to_wind - curve.from_wind), 0.0f, 1.0f);
    const float s = std::pow(t * t * (3.0f - 2.0f * t), std::max(curve.power, 0.1f));
    return curve.low + (curve.high - curve.low) * s;
}

// One cascade of the FFT settings' sea: a Phillips spectrum (Tessendorf 2001) on the patch the settings make it on,
// in their simulation units, stretched over the water by its spatial scale; the waves keep their unstretched
// frequencies, sped by the cascade's clock (so they do not follow deep-water dispersion on the water: the game's look).
CascadeSpectrum FftSpectrum(const FftSea &sea, size_t c, const Cascade &cascade, float wind_speed, float direction)
{
    const FftCascade &settings = sea.cascades[c];
    const FftCascadeEngine &engine = kFftEngine[c];
    const int n = cascade.size;
    const double patch = static_cast<double>(settings.size) * kFftWorldScale; // simulation units
    const double dk = 2.0 * std::numbers::pi / patch;
    const double wind = static_cast<double>(sea.wind_speed) * std::sqrt(kFftWorldScale); // simulation units
    const double longest = wind * wind / kGravity;
    const double short_k =
        engine.short_cutoff > 0.0f ? 2.0 * std::numbers::pi / (engine.short_cutoff * kFftWorldScale) : 0.0;
    const double long_k =
        engine.long_cutoff > 0.0f ? 2.0 * std::numbers::pi / (engine.long_cutoff * kFftWorldScale) : 0.0;
    const double angle = direction + engine.turn;
    const double wx = std::cos(angle), wz = std::sin(angle);
    // The game's transform scales heights by 1 / (128 N) for its N x N texture; the displacement factor, the wind's
    // strength and the cascade's intensity.
    const double scale = kFftDisplacement / kFftWorldScale * FftCascadeStrength(c, wind_speed) * settings.intensity /
                         (128.0 * engine.reference_size);
    CascadeSpectrum spectrum;
    spectrum.amplitude.assign(static_cast<size_t>(n) * n, {});
    spectrum.omega.assign(spectrum.amplitude.size(), 0.0f);
    spectrum.choppiness = settings.choppiness;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++)
        {
            const int kx = Signed(x, n), ky = Signed(y, n);
            if ((kx == 0 && ky == 0) || kx == -n / 2 || ky == -n / 2)
                continue;
            const double k = dk * std::hypot(kx, ky);
            const double along = (kx * wx + ky * wz) * dk / k;
            double p = engine.amplitude * std::exp(-1.0 / (k * k * longest * longest)) / (k * k * k * k);
            p *= (1.0 - engine.alignment) + engine.alignment * along * along;
            if (along < 0.0)
                p *= engine.opposite;
            if (short_k > 0.0)
                p *= std::exp(-std::pow(k / short_k, 4.0));
            if (long_k > 0.0)
                p *= std::exp(-std::pow(long_k / k, 4.0));
            const size_t i = static_cast<size_t>(y) * n + x;
            spectrum.amplitude[i] = std::complex<float>(Draw(c, kx, ky) * (std::sqrt(p) * scale));
            spectrum.omega[i] = static_cast<float>(settings.speed * std::sqrt(kGravity * k));
        }
    return spectrum;
}
// The script waves' long waves on `cascade` (made on the patch the layout gives it): a swell of the scripts' length
// travelling with the wind (direction as FftSpectrum's), at deep water's frequencies on the water, of significant
// height `hs` (the scripts' scale is positive). A peak shorter than the cascade holds (four samples) stands at the
// shortest wave it holds.
CascadeSpectrum ScriptSwell(const Cascade &cascade, const ScriptWaves &waves, float direction, double hs)
{
    const int n = cascade.size;
    const double dk = 2.0 * std::numbers::pi / cascade.patch;
    const double length =
        std::max(static_cast<double>(kFrameTexels / (kWavesPerTile * waves.scale1)), 4.0 * cascade.patch / n);
    const double peak = std::sqrt(kGravity * 2.0 * std::numbers::pi / length);
    CascadeSpectrum spectrum;
    spectrum.amplitude.assign(static_cast<size_t>(n) * n, {});
    spectrum.omega.assign(spectrum.amplitude.size(), 0.0f);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++)
        {
            const int kx = Signed(x, n), ky = Signed(y, n);
            if ((kx == 0 && ky == 0) || kx == -n / 2 || ky == -n / 2)
                continue;
            const double k = dk * std::hypot(kx, ky);
            const double omega = std::sqrt(kGravity * k);
            const double spread =
                std::pow(std::abs(std::cos(0.5 * (std::atan2(ky, kx) - direction))), 2.0 * kSwellSpreading);
            // S(omega) d omega / d k / k: the frequency spectrum over the polar wavenumber plane, per sample.
            const double density = Jonswap(omega, peak) * (kGravity / (2.0 * omega)) / k * spread * dk * dk;
            const size_t i = static_cast<size_t>(y) * n + x;
            spectrum.amplitude[i] = std::complex<float>(Draw(0, kx, ky) * std::sqrt(density));
            spectrum.omega[i] = static_cast<float>(omega);
        }
    const double variance = HeightVariance({spectrum});
    if (variance <= 0.0)
        throw std::runtime_error("sea: the long waves' cascade holds no swell of " + std::to_string(length) + " m");
    for (std::complex<float> &a : spectrum.amplitude)
        a *= static_cast<float>(hs / std::sqrt(16.0 * variance));
    return spectrum;
}

// A sheltered place's chop under the height `hs` (metres, under the chop's own): its longer waves taken out by a smooth
// high-pass, the amplitude times k^2 / (k^2 + k0^2), with k0 found by bisection, so the short waves keep the relief
// and the place's level holds. A fetch-limited sea is short in the same way.
void ShelterChop(CascadeSpectrum &spectrum, double hs)
{
    const double target = hs * hs / 16.0;
    const auto variance = [&](double k0) {
        double sum = 0.0;
        for (size_t i = 0; i < spectrum.amplitude.size(); i++)
        {
            const double k = static_cast<double>(spectrum.omega[i]) * spectrum.omega[i] / kGravity;
            const double w = k * k / (k * k + k0 * k0);
            sum += std::norm(std::complex<double>(spectrum.amplitude[i])) * w * w;
        }
        return 2.0 * sum;
    };
    const float omega_max = *std::max_element(spectrum.omega.begin(), spectrum.omega.end());
    double low = 0.0, high = 4.0 * omega_max * omega_max / kGravity;
    for (int step = 0; step < 48; step++)
    {
        const double mid = 0.5 * (low + high);
        (variance(mid) > target ? low : high) = mid;
    }
    const double rest = variance(high);
    const double fit = rest > target ? std::sqrt(target / rest) : 1.0;
    for (size_t i = 0; i < spectrum.amplitude.size(); i++)
    {
        const double k = static_cast<double>(spectrum.omega[i]) * spectrum.omega[i] / kGravity;
        spectrum.amplitude[i] *= static_cast<float>(fit * k * k / (k * k + high * high));
    }
}
} // namespace

float FftCascadeStrength(size_t cascade, float wind_speed)
{
    const float wind = std::clamp((wind_speed - kFftCalmWind) / (kFftFullWind - kFftCalmWind), 0.0f, 1.0f);
    return Curve(kFftEngine[cascade].strength, wind) * kFftStrength;
}

float FftCascadeFullWind(size_t cascade)
{
    return kFftCalmWind + kFftEngine[cascade].strength.to_wind * (kFftFullWind - kFftCalmWind);
}

bool SeaInput::LongWaves() const
{
    return !in_location || fft.script_wave_heights;
}

bool SeaInput::operator==(const SeaInput &other) const
{
    // Settings whose height does not follow the script waves ignore them.
    return fft == other.fft && wind_speed == other.wind_speed && wind_direction == other.wind_direction &&
           LongWaves() == other.LongWaves() && (!fft.script_wave_heights || script == other.script);
}

std::vector<Cascade> SeaLayout(const SeaInput &input, int count, int size)
{
    if (count < 1 || count > static_cast<int>(input.fft.cascades.size()) || size < 8 || (size & (size - 1)) != 0)
        throw std::invalid_argument("sea: no cascade layout of " + std::to_string(count) + " x " +
                                    std::to_string(size));
    std::vector<Cascade> layout(count);
    for (int i = 0; i < count; i++)
    {
        const FftCascade &c = input.fft.cascades[i];
        layout[i] = {size, c.size * kFftWorldScale * c.spatial_scale};
    }
    return layout;
}

ScriptSea MapScriptWaves(const ScriptWaves &waves)
{
    const float total = waves.amp1 + waves.amp2;
    const float cap = total > waves.max_sea_height && total > 0.0f ? waves.max_sea_height / total : 1.0f;
    return {kHsPerAmp * cap * waves.amp1, kHsPerAmp * cap * waves.amp2, kMeanPerAmp * total * cap};
}

std::optional<Whitecaps> ScriptWhitecaps(const SeaInput &input)
{
    std::optional<Whitecaps> caps = input.fft.whitecaps;
    const std::optional<StormWhitecaps> &storm = input.fft.script_storm_whitecaps;
    if (!caps || !storm || !input.fft.script_wave_heights)
        return caps;
    const float t = std::clamp(
        (MapScriptWaves(input.script).Hs() - storm->from_height) / (storm->to_height - storm->from_height), 0.0f, 1.0f);
    const float s = t * t * (3.0f - 2.0f * t);
    caps->threshold += (storm->threshold - caps->threshold) * s;
    caps->strength += (storm->strength - caps->strength) * s;
    return caps;
}

float ScriptSea::Hs() const
{
    return std::hypot(hs_long, hs_short);
}

SeaSpectra BuildSea(const SeaInput &input, const std::vector<Cascade> &layout)
{
    SeaSpectra out;
    for (size_t c = 0; c < layout.size(); c++)
        out.spectra.push_back(FftSpectrum(input.fft, c, layout[c], input.wind_speed, input.wind_direction));
    if (!input.LongWaves())
        std::ranges::fill(out.spectra[0].amplitude, std::complex<float>{});
    if (!input.fft.script_wave_heights)
        return out; // the waves stand about the still level, as the wind lets them
    // The script waves' heights over the wind's sea of the settings. The long waves stand on the largest cascade: a
    // swell of the scripts' length along the wind (ScriptSwell; without the scripts' scale the wind's long waves stay,
    // which SEA reports) in place of the wind's long waves, at their height first; at the scripts' height then, and
    // where it grows, the cascade's lean shrinks by as much, so a swell is tall, not folded. The next cascade is the
    // chop: never below the wind's own (a calm or a harbour under the scripts' cap keeps the wind's relief, as the old
    // sea kept its bump maps), raised to the short waves' height or to the settings' share of the long waves' (a storm
    // breaks into whitecaps), its lean kept: its folds make the whitecaps. The finest keeps the wind's own ripples. A
    // single cascade carries the whole sea's height. Under a cap lower than the wind's whole sea (a harbour, a beach)
    // the place is sheltered: the chop's and the ripples' amplitudes, so their slopes, shrink by the share of the
    // wind's sea the cap leaves, as a short fetch's do; the open sea's would scatter a harbour's mirror into noise.
    const ScriptSea script = MapScriptWaves(input.script);
    const double wind_sea = std::sqrt(16.0 * HeightVariance(out.spectra));
    const auto height = [&](size_t c) { return std::sqrt(16.0 * HeightVariance({out.spectra[c]})); };
    const auto scale = [&](size_t c, double factor, bool lean) {
        for (std::complex<float> &a : out.spectra[c].amplitude)
            a *= static_cast<float>(factor);
        if (lean)
            out.spectra[c].choppiness /= static_cast<float>(std::max(factor, 1.0));
    };
    const auto factor = [&](size_t c, double hs) {
        const double own = height(c);
        return own > 0.0 ? hs / own : 0.0;
    };
    if (out.spectra.size() == 1)
        scale(0, factor(0, script.Hs()), true);
    else
    {
        if (script.hs_long > 0.0f && input.script.scale1 > 0.0f)
        {
            CascadeSpectrum swell = ScriptSwell(layout[0], input.script, input.wind_direction, height(0));
            swell.choppiness = out.spectra[0].choppiness;
            out.spectra[0] = std::move(swell);
        }
        scale(0, factor(0, script.hs_long), true);
        // The scripts' cap is the whole sea's height (a land place's 0.5, boarding's 1.2): a chop the wind raised over
        // what the cap leaves beside the long waves and the finest cascade is sheltered down to it, never below the
        // short waves' own height.
        const double cap = kHsPerAmp * input.script.max_sea_height;
        double room = cap * cap - static_cast<double>(script.hs_long) * script.hs_long;
        for (size_t c = kFftMainCascade + 1; c < out.spectra.size(); c++)
            room -= 16.0 * HeightVariance({out.spectra[c]});
        const double chop = std::max(std::sqrt(std::max(room, 0.0)), static_cast<double>(script.hs_short));
        if (height(kFftMainCascade) > chop)
            ShelterChop(out.spectra[kFftMainCascade], chop);
        else
            scale(kFftMainCascade, std::max(factor(kFftMainCascade, script.hs_short), 1.0), false);
        if (cap > 0.0 && cap < wind_sea)
            for (size_t c = kFftMainCascade; c < out.spectra.size(); c++)
                scale(c, cap / wind_sea, false);
    }
    out.mean_level = script.mean_level;
    return out;
}

double HeightVariance(const std::vector<CascadeSpectrum> &spectra)
{
    double sum = 0.0;
    for (const CascadeSpectrum &spectrum : spectra)
        for (const std::complex<float> a : spectrum.amplitude)
            sum += std::norm(std::complex<double>(a));
    return 2.0 * sum;
}
} // namespace storm::sea::ocean
