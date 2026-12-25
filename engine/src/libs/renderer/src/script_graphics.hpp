#pragma once

// The graphics options a game's scripts set through the Graphics_* natives (Caribbean Legend's options screen), as
// the engine's graphics options (graphics_options.hpp). Free of the engine: tests/script_graphics runs it as it is.
// README.md, "Graphics options of the game's scripts".

#include "graphics_options.hpp"
#include "os_window.hpp"
#include "picture_tone.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace storm::render
{
// Each field as the scripts last set it; unset ones leave the option as it is.
struct ScriptGraphics
{
    std::optional<int> shadows;           // Graphics_SetShadows: 0 off, 1..3 the game's levels
    std::optional<int> lamp_shadows;      // Graphics_SetDynamicShadows: 0 off, 1..3 low, medium, high
    std::optional<int> ambient_occlusion; // Graphics_SetSSAO: 0 off, 1 medium, 2 high
    std::optional<int> fxaa;              // Graphics_SetFXAA: 0 off, else its quality + 1
    std::optional<int> ssaa;              // Graphics_SetSSAA: 0 off, else its scale + 1
    bool taa = false;                     // Graphics_SetTAA: its TAA (its default) asked
    bool dlss = false;                    // Graphics_SetDLSS: its DLAA or DLSS asked
    std::optional<int> anisotropy;        // Graphics_(Preview)AnisotropicFiltering: 0 off, else the level
    std::optional<float> temperature;     // Graphics_SetTemperature: -1 cool .. 1 warm
    std::optional<float> saturation;      // Graphics_SetSaturation: 0 grey .. 1 as it is .. 2
};

struct ScriptOptionValue
{
    const char *option;
    int value;
    bool operator==(const ScriptOptionValue &) const = default;
};

inline int DesktopDefault(const char *option)
{
    return FindGraphicsOption(option)->desktop;
}

// What the scripts' on brings back where the game knows only on and off: the level the player last had on.
struct ScriptKeptLevels
{
    int anti_aliasing = DesktopDefault("anti_aliasing");     // of those that smooth the scene's edges, not SMAA
    int sea_reflections = DesktopDefault("sea_reflections"); // above the sky alone

    void Keep(int kept_anti_aliasing, int kept_sea_reflections)
    {
        if (kept_anti_aliasing > 1)
            anti_aliasing = kept_anti_aliasing;
        if (kept_sea_reflections > 0)
            sea_reflections = kept_sea_reflections;
    }
};

// The game's anti-aliasing by what each of its modes is for, as the anti_aliasing option. Its TAA (its default) and
// DLAA smooth every edge of the scene, the alpha-tested leaves and the rigging among them: so do our MSAA with alpha to
// coverage, 4x by default, and our temporal anti-aliasing, and the one the player has chosen (`smooth`) stands for
// them. Its FXAA, a pass over the finished picture, is our SMAA. Its supersampling is MSAA, 2x for its Normal and 4x
// above. Off is off.
inline int ScriptAntiAliasingOf(const ScriptGraphics &g, int smooth)
{
    if (g.taa || g.dlss)
        return smooth;
    if (g.fxaa.value_or(0) > 0)
        return 1;
    if (const int ssaa = g.ssaa.value_or(0); ssaa > 0)
        return ssaa == 1 ? 2 : 3;
    return 0;
}

// Whether the scripts' TAA is answered as on: the mode the player chose, whatever draws it. Answered as off, the
// options screen would show no anti-aliasing while MSAA draws.
inline bool ScriptTaaShown(const ScriptGraphics &g, int anti_aliasing)
{
    return g.taa && anti_aliasing != 0;
}

// The game's dynamic shadows, off to high, as the lamp_shadows option: high, its default, is the desktop's.
inline constexpr int kScriptLampShadows[] = {0, 4, 8, 16};

inline int ScriptLampShadowsOf(int step)
{
    return kScriptLampShadows[std::clamp<int>(step, 0, std::size(kScriptLampShadows) - 1)];
}

// The step whose lamps cover the `lamps` that run.
inline int ScriptLampShadowsStep(int lamps)
{
    const auto step = std::ranges::lower_bound(kScriptLampShadows, lamps);
    return static_cast<int>(
        std::min<std::ptrdiff_t>(step - std::begin(kScriptLampShadows), std::size(kScriptLampShadows) - 1));
}

// The game's three qualities of its FFT ocean: the numbers its options screen sets each by, and the sea_detail option
// it is drawn as. The middle one, its default, is the desktop's.
struct ScriptSeaQuality
{
    float textures;
    int geometry;
    bool refraction;
    int sea_detail;
};
inline constexpr ScriptSeaQuality kScriptSeaQualities[] = {{0.5f, 1, false, 1}, {1.0f, 2, true, 2}, {1.0f, 4, true, 3}};

// The quality with these numbers; none: not one of the game's.
inline std::optional<int> ScriptSeaQualityOf(float textures, int geometry, bool refraction)
{
    for (int i = 0; i < static_cast<int>(std::size(kScriptSeaQualities)); ++i)
        if (const auto &q = kScriptSeaQualities[i];
            q.textures == textures && q.geometry == geometry && q.refraction == refraction)
            return i;
    return std::nullopt;
}

// The quality the running sea_detail is shown as.
inline int ScriptSeaQualityShown(int sea_detail)
{
    return std::clamp(sea_detail - 1, 0, static_cast<int>(std::size(kScriptSeaQualities)) - 1);
}

// The game's shadow levels 1..3 on our two sun shadow qualities; its occlusion: medium, its default, is the desktop's,
// high the strong one. Anti-aliasing: ScriptAntiAliasingOf; anisotropy: the nearest level not below.
inline std::vector<ScriptOptionValue> ScriptGraphicsOptions(const ScriptGraphics &g, const ScriptKeptLevels &levels)
{
    std::vector<ScriptOptionValue> options;
    if (g.shadows)
        options.push_back({"sun_shadows", std::clamp(*g.shadows, 0, 2)});
    if (g.lamp_shadows)
        options.push_back({"lamp_shadows", ScriptLampShadowsOf(*g.lamp_shadows)});
    if (g.ambient_occlusion)
        options.push_back({"ambient_occlusion", *g.ambient_occlusion <= 0   ? 0
                                                : *g.ambient_occlusion == 1 ? DesktopDefault("ambient_occlusion")
                                                                            : 3});
    if (g.fxaa || g.ssaa || g.taa || g.dlss)
        options.push_back({"anti_aliasing", ScriptAntiAliasingOf(g, levels.anti_aliasing)});
    if (g.anisotropy)
    {
        const auto choices = FindGraphicsOption("anisotropic_filtering")->choices;
        const auto level = std::ranges::find_if(choices, [&](int l) { return l >= *g.anisotropy; });
        options.push_back({"anisotropic_filtering", level == choices.end() ? choices.back() : *level});
    }
    if (g.temperature)
        options.push_back({"colour_temperature",
                           static_cast<int>(std::lround(std::clamp(*g.temperature, -1.0f, 1.0f) * 100.0f)) + 100});
    if (g.saturation)
        options.push_back(
            {"colour_saturation", static_cast<int>(std::lround(std::clamp(*g.saturation, 0.0f, 2.0f) * 100.0f))});
    return options;
}

// The D3D9 glow's intensity (SetGlowParams) as fx_bloom_strength, % of the preset's bloom: 50, the legacy games'
// default, is the bloom as it is.
inline int BloomStrengthOfGlow(int intensity)
{
    return std::max(intensity, 0) * 2;
}

// The defaults of the scripts' gamma and contrast sliders (GAMMA_DEFAULT, CONTRAST_DEFAULT): the picture as it is.
inline constexpr float kScriptGammaAsIs = 1.06f, kScriptContrastAsIs = 1.006f;

// Graphics_SetGamma, _SetContrast and _SetBrightness as the picture's tone. The game's brightness is an offset to the
// exposure's gain, which never falls below 0.1; its contrast belongs to the tone curve.
inline PictureTone ScriptPictureTone(float gamma, float contrast, float brightness)
{
    return {.exposure = std::log2(std::max(0.1f, 1.0f + brightness)),
            .contrast = contrast / kScriptContrastAsIs,
            .gamma = gamma / kScriptGammaAsIs};
}

// The tone as effects options, in thousandths; what may be below zero counts from a neutral above it, for a negative
// option is the preset's own value.
inline std::vector<EffectsOption> PictureToneEffects(const PictureTone &tone)
{
    const auto thousandths = [](float value) { return std::max(static_cast<int>(std::lround(value * 1000.0f)), 0); };
    return {{"fx_exposure", thousandths(tone.exposure + 5.0f)},
            {"fx_contrast", thousandths(tone.contrast)},
            {"fx_gamma", thousandths(tone.gamma)},
            {"fx_gain", thousandths(tone.gain)},
            {"fx_offset", thousandths(tone.offset + 1.0f)}};
}

// Registers the natives (the renderer's script library).
void RegisterScriptGraphics();

// The sizes the game offers of the display's modes: at least 800x600 at 60 Hz or more (or an unknown rate), each
// once, by width then height.
inline std::vector<std::pair<int, int>> ScriptDisplaySizes(std::span<const DisplayMode> modes)
{
    std::vector<std::pair<int, int>> sizes;
    for (const DisplayMode &mode : modes)
        if (mode.width >= 800 && mode.height >= 600 && (mode.refresh_hz >= 60 || mode.refresh_hz == 0))
            sizes.emplace_back(mode.width, mode.height);
    std::sort(sizes.begin(), sizes.end());
    sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());
    return sizes;
}
} // namespace storm::render
