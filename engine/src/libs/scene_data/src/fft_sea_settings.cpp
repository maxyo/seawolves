// Resource/INI/FFTSettings.json: the cascades of the game's own FFT sea.
#include "json_reader.hpp"

#include <algorithm>

namespace storm::scene_data
{
namespace
{
using detail::Json;
using detail::Reader;

void ReadCascade(Reader &reader, const Json &object, const std::string &path, FftCascadeSettings &out)
{
    reader.Require(object, path, {"size", "speed", "intensity", "spatialScale", "choppiness"});
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        float *field = key == "size"           ? &out.size
                       : key == "speed"        ? &out.speed
                       : key == "intensity"    ? &out.intensity
                       : key == "spatialScale" ? &out.spatial_scale
                       : key == "choppiness"   ? &out.choppiness
                                               : nullptr;
        if (!field)
            return false;
        if (reader.Float(value, child, *field) && *field < 0.0f)
            reader.Error(child, "must not be negative");
        return true;
    });
    if (out.size <= 0.0f || out.spatial_scale <= 0.0f)
        reader.Error(path, "size and spatialScale must be above 0");
}
// A period's water look keys, by name (FftSeaSettings::water: all of them in every period, or none).
struct LookKey
{
    const char *name;
    float FftSeaAppearance::*field;
};
constexpr LookKey kLookKeys[] = {
    {"water_brightness", &FftSeaAppearance::water_brightness},
    {"reflection_intensity", &FftSeaAppearance::reflection_intensity},
    {"reflection_clarity", &FftSeaAppearance::reflection_clarity},
    {"reflection_distortion", &FftSeaAppearance::reflection_distortion},
    {"reflection_sky_brightness", &FftSeaAppearance::reflection_sky_brightness},
    {"reflection_fresnel_power", &FftSeaAppearance::reflection_fresnel_power},
    {"reflection_facing_strength", &FftSeaAppearance::reflection_facing_strength},
    {"reflection_grazing_limit", &FftSeaAppearance::reflection_grazing_limit},
    {"reflection_brightness_limit", &FftSeaAppearance::reflection_brightness_limit},
    {"sun_glare_intensity", &FftSeaAppearance::sun_glare_intensity},
    {"sun_glare_sharpness", &FftSeaAppearance::sun_glare_sharpness},
    {"sun_glare_brightness_limit", &FftSeaAppearance::sun_glare_brightness_limit},
    {"moon_glare_intensity", &FftSeaAppearance::moon_glare_intensity},
    {"moon_glare_sharpness", &FftSeaAppearance::moon_glare_sharpness},
    {"moon_glare_brightness_limit", &FftSeaAppearance::moon_glare_brightness_limit},
};
constexpr size_t kLookKeyCount = std::size(kLookKeys) + 1; // and deep_color
// Known keys the sea does not draw: the colour of shallow water by the game's baked map of the sea floor's depth,
// which no game file gives us (the period's shallow_color, fft_color_depth, fft_color_depth_fade).
constexpr std::string_view kUndrawnKeys[] = {"shallow_color", "fft_color_depth", "fft_color_depth_fade"};
bool Undrawn(const std::string &key)
{
    return std::find(std::begin(kUndrawnKeys), std::end(kUndrawnKeys), key) != std::end(kUndrawnKeys);
}

// Returns how many of the period's water look keys it holds.
size_t ReadAppearance(Reader &reader, const Json &object, const std::string &path, FftSeaAppearance &out)
{
    size_t look_keys = 0;
    reader.Require(object, path, {"foam_color", "foam_brightness", "foam_roughness", "sea_foam_opacity"});
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        if (key == "foam_color")
            return reader.Color(value, child, out.foam_color), true;
        if (key == "deep_color")
        {
            look_keys += reader.Color(value, child, out.deep_color);
            return true;
        }
        if (Undrawn(key))
            return true;
        for (const LookKey &k : kLookKeys)
            if (key == k.name)
            {
                look_keys += reader.Float(value, child, out.*k.field);
                return true;
            }
        float *field = key == "foam_brightness"    ? &out.foam_brightness
                       : key == "foam_roughness"   ? &out.foam_roughness
                       : key == "sea_foam_opacity" ? &out.sea_foam_opacity
                                                   : nullptr;
        return field ? (reader.Float(value, child, *field), true) : false;
    });
    return look_keys;
}

// The water's keys at the top level of the file, by name.
struct WaterKey
{
    const char *name;
    float FftWaterSettings::*field;
};
constexpr WaterKey kWaterKeys[] = {
    {"fft_deep_opacity", &FftWaterSettings::deep_opacity},
    {"fft_shallow_opacity", &FftWaterSettings::shallow_opacity},
    {"fft_depth_opacity", &FftWaterSettings::depth_opacity},
    {"fft_power_opacity", &FftWaterSettings::power_opacity},
    {"fft_absorbtion", &FftWaterSettings::absorption},
    {"fft_shore_fade", &FftWaterSettings::shore_fade},
    {"fft_horizon_sea_strength", &FftWaterSettings::horizon_strength},
    {"fft_horizon_sea_start", &FftWaterSettings::horizon_start},
    {"fft_horizon_sea_end", &FftWaterSettings::horizon_end},
};

// The whitecap keys at the top level of the file, by name.
struct WhitecapKey
{
    const char *name;
    float FftWhitecapSettings::*field;
};
constexpr WhitecapKey kWhitecapKeys[] = {
    {"fft_sea_foam_threshold", &FftWhitecapSettings::threshold},
    {"fft_sea_foam_softness", &FftWhitecapSettings::softness},
    {"fft_sea_foam_strength", &FftWhitecapSettings::strength},
    {"fft_sea_foam_source", &FftWhitecapSettings::source},
    {"fft_sea_foam_generation", &FftWhitecapSettings::generation},
    {"fft_sea_foam_decay", &FftWhitecapSettings::decay},
    {"fft_foam_pattern_world_size", &FftWhitecapSettings::pattern_world_size},
    {"fft_foam_cutoff", &FftWhitecapSettings::cutoff},
    {"fft_foam_softness", &FftWhitecapSettings::draw_softness},
    {"fft_foam_fade_start", &FftWhitecapSettings::fade_start},
    {"fft_foam_fade_end", &FftWhitecapSettings::fade_end},
};
constexpr const char *kPeriodNames[kPeriods] = {"dawn", "day", "sunset", "night"};

struct IslandKey
{
    const char *name;
    float FftIslandWaves::*field;
};
constexpr IslandKey kIslandKeys[] = {
    {"fft_island_waves_near_strength", &FftIslandWaves::near_strength},
    {"fft_island_waves_inner_distance", &FftIslandWaves::inner_distance},
    {"fft_island_waves_outer_distance", &FftIslandWaves::outer_distance},
    {"fft_island_waves_curve", &FftIslandWaves::curve},
};
} // namespace

FftSeaSettings ParseFftSeaSettings(std::string_view json, Report &report)
{
    Reader reader(report);
    FftSeaSettings out;
    Json root;
    if (!reader.Parse(json, root))
        return out;
    reader.Require(root, "$", {"simulation", "fft_wind_speed", "appearance"});
    bool whitecaps = false;
    FftWhitecapSettings caps;
    size_t cap_keys = 0;
    FftWaterSettings water;
    size_t water_keys = 0, look_keys = 0;
    bool island_waves = false;
    FftIslandWaves island;
    size_t island_keys = 0;
    reader.Object(root, "$", [&](const std::string &key, const Json &value, const std::string &path) {
        if (key == "fft_sea_foam_enabled")
            return reader.Bool(value, path, whitecaps), true;
        if (key == "fft_island_waves_enabled")
            return reader.Bool(value, path, island_waves), true;
        for (const IslandKey &k : kIslandKeys)
            if (key == k.name)
            {
                island_keys += reader.Float(value, path, island.*k.field);
                return true;
            }
        if (key == "fft_shore_fft_full_depth")
        {
            if (reader.Float(value, path, out.shore_full_depth) && out.shore_full_depth <= 0.0f)
                reader.Error(path, "must be above 0");
            return true;
        }
        for (const WhitecapKey &k : kWhitecapKeys)
            if (key == k.name)
            {
                if (reader.Float(value, path, caps.*k.field))
                    cap_keys++;
                return true;
            }
        for (const WaterKey &k : kWaterKeys)
            if (key == k.name)
            {
                water_keys += reader.Float(value, path, water.*k.field);
                return true;
            }
        if (Undrawn(key))
            return true;
        if (key == "appearance")
        {
            reader.Require(value, path, {"dawn", "day", "sunset", "night"});
            reader.Object(value, path, [&](const std::string &name, const Json &object, const std::string &child) {
                for (size_t p = 0; p < kPeriods; p++)
                    if (name == kPeriodNames[p])
                    {
                        look_keys += ReadAppearance(reader, object, child, out.appearance[p]);
                        return true;
                    }
                return false;
            });
            return true;
        }
        if (key == "fft_wind_speed")
        {
            if (reader.Float(value, path, out.wind_speed) && out.wind_speed <= 0.0f)
                reader.Error(path, "must be above 0");
            return true;
        }
        if (key != "simulation")
            return false;
        reader.Require(value, path, {"micro", "main", "macro"});
        reader.Object(value, path, [&](const std::string &name, const Json &object, const std::string &child) {
            if (name == "micro" || name == "main" || name == "macro")
            {
                ReadCascade(reader, object, child, name == "micro" ? out.micro : name == "main" ? out.main : out.macro);
                return true;
            }
            if (name == "mainWarpStrength")
                return reader.Float(object, child, out.main_warp_strength), true;
            if (name == "mainWarpWorldSize")
                return reader.Float(object, child, out.main_warp_world_size), true;
            return false;
        });
        return true;
    });
    if (whitecaps)
    {
        if (cap_keys == std::size(kWhitecapKeys))
            out.whitecaps = caps;
        else
            reader.Error("$", "fft_sea_foam_enabled without all of the whitecaps' keys");
    }
    if (island_waves)
    {
        if (island_keys == std::size(kIslandKeys) && island.outer_distance > island.inner_distance)
            out.island_waves = island;
        else
            reader.Error("$", "fft_island_waves_enabled without all of its keys, or the outer distance not beyond the "
                              "inner");
    }
    if (water_keys == std::size(kWaterKeys) && look_keys == kPeriods * kLookKeyCount)
        out.water = water;
    else if (water_keys + look_keys > 0)
        reader.Error("$", "the water's look needs all of its keys at the top level and in every period");
    return out;
}

FftSeaAppearance BlendFftAppearance(const std::array<FftSeaAppearance, kPeriods> &appearance,
                                    const std::array<float, kPeriods> &shares)
{
    FftSeaAppearance out;
    for (size_t p = 0; p < kPeriods; p++)
    {
        const FftSeaAppearance &look = appearance[p];
        const float w = shares[p];
        for (size_t i = 0; i < 3; i++)
        {
            out.foam_color[i] += w * look.foam_color[i];
            out.deep_color[i] += w * look.deep_color[i];
        }
        out.foam_brightness += w * look.foam_brightness;
        out.foam_roughness += w * look.foam_roughness;
        out.sea_foam_opacity += w * look.sea_foam_opacity;
        for (const LookKey &k : kLookKeys)
            out.*k.field += w * look.*k.field;
    }
    return out;
}
} // namespace storm::scene_data
