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
} // namespace

FftSeaSettings ParseFftSeaSettings(std::string_view json, Report &report)
{
    Reader reader(report);
    FftSeaSettings out;
    Json root;
    if (!reader.Parse(json, root))
        return out;
    reader.Require(root, "$", {"simulation", "fft_wind_speed"});
    reader.Object(root, "$", [&](const std::string &key, const Json &value, const std::string &path) {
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
    return out;
}
} // namespace storm::scene_data
