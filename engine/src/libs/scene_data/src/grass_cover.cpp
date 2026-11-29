// Resource/INI/grass.json: how the grass thins and takes the ground's tint with the distance.
#include "json_reader.hpp"

namespace storm::scene_data
{
using detail::Json;
using detail::Reader;

GrassCover ParseGrassCover(std::string_view json, Report &report)
{
    Reader reader(report);
    GrassCover out;
    Json root;
    if (!reader.Parse(json, root))
        return out;
    reader.Object(root, "$", [&](const std::string &key, const Json &value, const std::string &path) {
        if (key == "enabled")
            reader.Bool(value, path, out.enabled);
        else if (key == "tint")
            reader.Color(value, path, out.tint);
        else if (key == "start" || key == "transition" || key == "far_density" || key == "strength")
        {
            float &field = key == "start"         ? out.start
                           : key == "transition"  ? out.transition
                           : key == "far_density" ? out.far_density
                                                  : out.strength;
            const bool share = key == "far_density" || key == "strength";
            const float before = field;
            if (reader.Float(value, path, field) && !(field >= 0.0f && (!share || field <= 1.0f)))
            {
                reader.Error(path, share ? "must be in 0..1" : "must be 0 or more");
                field = before;
            }
        }
        else
            return false;
        return true;
    });
    return out;
}

std::map<std::string, std::string> ParseGrassPresets(std::string_view json, Report &report)
{
    Reader reader(report);
    std::map<std::string, std::string> out;
    Json root;
    if (!reader.Parse(json, root))
        return out;
    reader.Object(root, "$", [&](const std::string &key, const Json &value, const std::string &path) {
        if (key != "grass_preset")
            return true; // the library's other kinds belong to other readers
        reader.Object(value, path, [&](const std::string &name, const Json &preset, const std::string &at) {
            reader.Object(preset, at, [&](const std::string &field, const Json &text, const std::string &where) {
                std::string read;
                if (!reader.String(text, where, read))
                    return true;
                if (field == "albedo_texture")
                    out[name] = read;
                else if ((field == "rma_texture" || field == "normal_texture") && read.empty())
                    return true;
                else
                    return false;
                return true;
            });
            return true;
        });
        return true;
    });
    return out;
}

} // namespace storm::scene_data
