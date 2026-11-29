// <model>_surf.json: a place's painted shorelines and the profile of the waves breaking on them.
#include "json_reader.hpp"

#include <cmath>

namespace storm::scene_data
{
namespace
{
using detail::Json;
using detail::Reader;

constexpr size_t kMaxPoints = 4096;
constexpr float kMinGap = 0.001f;

void ReadProfile(Reader &reader, const Json &object, const std::string &path, SurfProfile &out)
{
    reader.Require(object, path, {"height", "spacing", "speed", "steepness", "variation", "foam"});
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        float *field = key == "height"            ? &out.height
                       : key == "spacing"         ? &out.spacing
                       : key == "speed"           ? &out.speed
                       : key == "steepness"       ? &out.steepness
                       : key == "variation"       ? &out.variation
                       : key == "foam"            ? &out.foam
                       : key == "seaBlendPercent" ? &out.sea_blend_percent
                       : key == "drawDistance"    ? &out.draw_distance
                                                  : nullptr;
        if (field)
        {
            if (reader.Float(value, child, *field) && *field < 0.0f)
                reader.Error(child, "must not be negative");
            return true;
        }
        if (key != "shoreFoam")
            return false;
        reader.Object(value, child, [&](const std::string &name, const Json &number, const std::string &leaf) {
            float v = 0.0f;
            if (reader.Float(number, leaf, v))
                out.shore_foam[name] = v;
            return true;
        });
        return true;
    });
    if (out.spacing <= 0.0f)
        reader.Error(path + ".spacing", "must be above 0");
}

void ReadPoints(Reader &reader, const Json &value, const std::string &path, int version, SurfStroke &out)
{
    if (!value.is_array() || value.size() < (out.closed ? 3u : 2u) || value.size() > kMaxPoints)
    {
        reader.Error(path, "expected 2 (3 closed) .. 4096 points");
        return;
    }
    const float min_width = out.from_island_mask ? 0.001f : 1.0f;
    for (size_t i = 0; i < value.size(); i++)
    {
        const std::string child = path + "[" + std::to_string(i) + "]";
        const Json &p = value[i];
        const bool directed = version >= 2 && p.is_array() && p.size() == 5;
        float v[5]{};
        if (!reader.Floats(p, child, std::span<float>(v, directed ? 5 : 3)))
            return;
        SurfPoint point{v[0], v[1], v[2], std::nullopt};
        if (point.width < min_width)
            reader.Error(child, "width below the minimum");
        if (directed)
        {
            const float length = std::hypot(v[3], v[4]);
            if (std::abs(length - 1.0f) > 0.001f)
                reader.Error(child, "direction not of unit length");
            point.direction = std::array<float, 2>{v[3] / length, v[4] / length};
        }
        if (!out.points.empty() && std::hypot(point.x - out.points.back().x, point.z - out.points.back().z) < kMinGap)
            reader.Error(child, "coincident with the point before");
        out.points.push_back(point);
    }
    if (out.closed && out.points.size() > 1 &&
        std::hypot(out.points.back().x - out.points.front().x, out.points.back().z - out.points.front().z) < kMinGap)
        reader.Error(path, "a closed stroke repeats its first point");
}

void ReadStroke(Reader &reader, const Json &object, const std::string &path, int version, SurfStroke &out)
{
    reader.Require(object, path, {"flip", "strength", "points"});
    // The points' rules depend on the flags: read those first.
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        if (key == "closed")
            return reader.Bool(value, child, out.closed), true;
        if (key == "flip")
            return reader.Bool(value, child, out.flip), true;
        if (key == "suppressWaves")
            return reader.Bool(value, child, out.suppress_waves), true;
        if (key == "fromIslandMask")
            return reader.Bool(value, child, out.from_island_mask), true;
        if (key == "strength")
            return reader.Float(value, child, out.strength), true;
        if (key == "suppressionDistance")
            return reader.Float(value, child, out.suppression_distance), true;
        return key == "points";
    });
    if (out.strength < 0.0f || out.suppression_distance < 0.0f)
        reader.Error(path, "strength and suppressionDistance must not be negative");
    if (object.is_object() && object.contains("points"))
        ReadPoints(reader, object["points"], path + ".points", version, out);
}
} // namespace

SurfMap ParseSurfMap(std::string_view json, Report &report)
{
    Reader reader(report);
    SurfMap out;
    Json root;
    if (!reader.Parse(json, root))
        return out;
    reader.Require(root, "$", {"version", "profile", "strokes"});
    int version = 0;
    if (root.is_object() && root.contains("version") && reader.Int(root["version"], "$.version", version) &&
        (version < 1 || version > 3))
        reader.Error("$.version", "unknown surf map version");
    reader.Object(root, "$", [&](const std::string &key, const Json &value, const std::string &path) {
        if (key == "version")
            return true;
        if (key == "preset")
            return reader.String(value, path, out.preset), true;
        if (key == "profile")
            return ReadProfile(reader, value, path, out.profile), true;
        if (key != "strokes")
            return false;
        if (!value.is_array())
        {
            reader.Error(path, "expected surf strokes");
            return true;
        }
        for (size_t i = 0; i < value.size(); i++)
            ReadStroke(reader, value[i], path + "[" + std::to_string(i) + "]", version, out.strokes.emplace_back());
        return true;
    });
    return out;
}
} // namespace storm::scene_data
