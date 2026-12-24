// spline-roads.json: the roads laid into a place's painted ground, as nodes and the paths through them.
#include "json_reader.hpp"

#include <algorithm>
#include <map>

namespace storm::scene_data
{
namespace
{
using detail::Json;
using detail::Reader;

constexpr float kMaxWidth = 1024.0f; // the game's

// An editor's id, a number or a text.
std::string Id(Reader &reader, const Json &value, const std::string &path)
{
    if (value.is_string() && !value.get<std::string>().empty())
        return value.get<std::string>();
    if (value.is_number_integer())
        return std::to_string(value.get<int64_t>());
    reader.Error(path, "expected an id");
    return {};
}

using Nodes = std::map<std::string, std::array<float, 3>>;

void ReadNode(Reader &reader, const Json &object, const std::string &path, Nodes &out)
{
    std::string id;
    std::array<float, 3> at{};
    reader.Require(object, path, {"Id", "X", "Y", "Z"});
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        if (key == "Id")
            return id = Id(reader, value, child), true;
        if (key.size() != 1 || key[0] < 'X' || key[0] > 'Z')
            return false;
        return reader.Float(value, child, at[size_t(key[0] - 'X')]), true;
    });
    if (!out.emplace(id, at).second)
        reader.Error(path + ".Id", "names a node twice");
}

void ReadPath(Reader &reader, const Json &object, const std::string &path, const Nodes &nodes, RoadPath &out)
{
    reader.Require(object, path, {"Id", "Nodes", "Width", "TileLength", "Material", "Normal", "EdgeWidth"});
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        if (key == "Id")
            return out.id = Id(reader, value, child), true;
        if (key == "Nodes")
        {
            if (!value.is_array() || value.size() < 2)
                return reader.Error(child, "a road has at least two nodes"), true;
            for (const Json &node : value)
            {
                const std::string id = Id(reader, node, child);
                if (const auto found = nodes.find(id); found != nodes.end())
                    out.nodes.push_back(found->second);
                else
                    reader.Error(child, "there is no node " + id);
            }
            return true;
        }
        if (key == "Width")
            return reader.Float(value, child, out.width), true;
        if (key == "TileLength")
            return reader.Float(value, child, out.tile_length), true;
        if (key == "EdgeWidth")
            return reader.Float(value, child, out.edge_width), true;
        if (key == "Material")
            return reader.String(value, child, out.albedo), true;
        if (key == "Normal")
            return reader.String(value, child, out.normal), true;
        if (key == "EdgeMask")
            return value.is_null() || reader.String(value, child, out.edge_mask), true;
        // Read by nothing: the parallax's depth, and a map of its own for the roughness the packed normal map holds.
        return key == "PomDepthMm" || (key == "Rma" && value.is_null());
    });
    if (!(out.width > 0.0f && out.width <= kMaxWidth) || !(out.tile_length > 0.0f) || !(out.edge_width >= 0.0f))
        reader.Error(path, "a road's width, tile or edge is out of range");
    if (out.albedo.empty() || out.normal.empty())
        reader.Error(path, "a road has no colour or normal map");
}
} // namespace

std::vector<RoadPath> ParseSplineRoads(std::string_view json, Report &report)
{
    Reader reader(report);
    std::vector<RoadPath> out;
    Json root;
    if (!reader.Parse(json, root))
        return out;
    Nodes nodes;
    reader.Require(root, "$", {"Version", "Nodes", "Paths"});
    reader.Object(root, "$", [&](const std::string &key, const Json &value, const std::string &path) {
        int version = 0;
        if (key == "Version")
        {
            if (reader.Int(value, path, version) && version != 1)
                reader.Error(path, "unknown version " + std::to_string(version));
            return true;
        }
        if (key != "Nodes" && key != "Paths")
            return false;
        if (!value.is_array())
            reader.Error(path, "expected a list");
        else if (key == "Nodes")
            for (size_t i = 0; i < value.size(); ++i)
                ReadNode(reader, value[i], path + "[" + std::to_string(i) + "]", nodes);
        return true;
    });
    if (!report.errors.empty())
        return out;
    const Json &paths = root["Paths"];
    for (size_t i = 0; i < paths.size(); ++i)
    {
        const size_t errors = report.errors.size();
        RoadPath road;
        ReadPath(reader, paths[i], "$.Paths[" + std::to_string(i) + "]", nodes, road);
        if (report.errors.size() == errors)
            out.push_back(std::move(road));
    }
    return out;
}
} // namespace storm::scene_data
