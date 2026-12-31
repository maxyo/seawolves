// resource/ini/pickups/<location>.json: the points of a place where the player finds items.
#include "json_reader.hpp"

#include <algorithm>

namespace storm::scene_data
{
namespace
{
using detail::Json;
using detail::Reader;

void ReadPoint(Reader &reader, const Json &object, const std::string &path, WorldPickup &out)
{
    reader.Require(object, path, {"id", "items", "position"});
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        if (key == "id")
            return reader.String(value, child, out.id), true;
        if (key == "items")
            return reader.StringList(value, child, out.items), true;
        if (key == "position")
            return reader.Floats(value, child, out.position), true;
        if (key == "rotation")
            return reader.Floats(value, child, out.rotation), true;
        if (key == "scale")
            return reader.Floats(value, child, out.scale), true;
        if (key == "respawnHours")
            return reader.Int(value, child, out.respawn_hours), true;
        return false;
    });
    if (out.id.empty() || out.items.empty())
        reader.Error(path, "a point has no id or no items");
    if (out.respawn_hours < 0 || std::ranges::any_of(out.scale, [](float s) { return !(s > 0.0f); }))
        reader.Error(path, "a point's scale or hours are out of range");
}
} // namespace

std::vector<WorldPickup> ParseWorldPickups(std::string_view json, Report &report)
{
    Reader reader(report);
    std::vector<WorldPickup> out;
    Json root;
    if (!reader.Parse(json, root))
        return out;
    reader.Require(root, "$", {"version", "points"});
    reader.Object(root, "$", [&](const std::string &key, const Json &value, const std::string &path) {
        int version = 0;
        if (key == "version")
        {
            if (reader.Int(value, path, version) && version != 1)
                reader.Error(path, "unknown version " + std::to_string(version));
            return true;
        }
        if (key != "points")
            return false;
        if (!value.is_array())
            return reader.Error(path, "expected a list"), true;
        for (size_t i = 0; i < value.size(); ++i)
        {
            const std::string at = path + "[" + std::to_string(i) + "]";
            const size_t errors = report.errors.size();
            WorldPickup point;
            ReadPoint(reader, value[i], at, point);
            if (std::ranges::any_of(out, [&](const WorldPickup &other) { return other.id == point.id; }))
                reader.Error(at + ".id", "names a point twice");
            if (report.errors.size() == errors)
                out.push_back(std::move(point));
        }
        return true;
    });
    return out;
}

} // namespace storm::scene_data
