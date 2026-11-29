// Resource/INI/FFTSettings.json: the cascades of the game's own FFT sea.
#include "json_reader.hpp"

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
void ReadAppearance(Reader &reader, const Json &object, const std::string &path, FftSeaAppearance &out)
{
    reader.Require(object, path, {"foam_color", "foam_brightness", "foam_roughness", "sea_foam_opacity"});
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        if (key == "foam_color")
            return reader.Color(value, child, out.foam_color), true;
        float *field = key == "foam_brightness"    ? &out.foam_brightness
                       : key == "foam_roughness"   ? &out.foam_roughness
                       : key == "sea_foam_opacity" ? &out.sea_foam_opacity
                                                   : nullptr;
        return field ? (reader.Float(value, child, *field), true) : false;
    });
}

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
    reader.Object(root, "$", [&](const std::string &key, const Json &value, const std::string &path) {
        if (key == "fft_sea_foam_enabled")
            return reader.Bool(value, path, whitecaps), true;
        for (const WhitecapKey &k : kWhitecapKeys)
            if (key == k.name)
            {
                if (reader.Float(value, path, caps.*k.field))
                    cap_keys++;
                return true;
            }
        if (key == "appearance")
        {
            reader.Require(value, path, {"dawn", "day", "sunset", "night"});
            reader.Object(value, path, [&](const std::string &name, const Json &object, const std::string &child) {
                for (size_t p = 0; p < kPeriods; p++)
                    if (name == kPeriodNames[p])
                        return ReadAppearance(reader, object, child, out.appearance[p]), true;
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
    return out;
}
} // namespace storm::scene_data
