// terrain-paint.json: the slots a place's ground is painted with and which of them each vertex of its models mixes.
#include "json_reader.hpp"

#include <algorithm>
#include <cctype>

namespace storm::scene_data
{
namespace
{
using detail::Json;
using detail::Reader;

constexpr float kMinScale = 0.01f, kMaxScale = 10000.0f; // the game's range for a tiling and for a tile's metres

bool InScale(float v)
{
    return v >= kMinScale && v <= kMaxScale;
}

bool Digest(const std::string &text)
{
    return text.size() == 64 &&
           std::ranges::all_of(text, [](char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'); });
}

void ReadSlot(Reader &reader, const Json &object, const std::string &path, PaintSlot &out)
{
    reader.Require(object, path, {"Albedo", "Normal", "Tiling"});
    float tiling = 1.0f, metres = 4.0f; // metres: the game's default
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        if (key == "Albedo")
            return reader.String(value, child, out.albedo), true;
        if (key == "Normal")
            return reader.String(value, child, out.normal), true;
        if (key == "Tiling")
            return reader.Float(value, child, tiling), true;
        if (key == "WorldTileMeters")
            return reader.Float(value, child, metres), true;
        if (key == "Projection")
        {
            std::string name;
            if (!reader.String(value, child, name))
                return true;
            if (name == "UV")
                out.projection = PaintSlot::Projection::ModelUv;
            else if (name == "WorldXZ")
                out.projection = PaintSlot::Projection::WorldXz;
            else if (name == "Triplanar")
                out.projection = PaintSlot::Projection::Triplanar;
            else
                reader.Error(child, "unknown projection '" + name + "'");
            return true;
        }
        // Read by nothing: the parallax's depth (the ground is drawn without one), and maps of their own for what the
        // two packed ones hold, which no file fills.
        return key == "PomDepthMm" || ((key == "Rma" || key == "Height") && value == "");
    });
    if (out.albedo.empty())
        return;
    if (out.normal.empty())
        reader.Error(path + ".Normal", "a painted slot has no normal map");
    const bool model_uv = out.projection == PaintSlot::Projection::ModelUv;
    if (!InScale(model_uv ? tiling : metres))
        reader.Error(path, "a tile outside 0.01 .. 10000");
    out.scale = model_uv ? tiling : 1.0f / metres;
}

void ReadPalettes(Reader &reader, const Json &value, const std::string &path, std::vector<PaintPalette> &out)
{
    if (!value.is_array() || value.empty())
        return reader.Error(path, "expected palettes");
    out.reserve(value.size());
    uint32_t begin = 0;
    for (size_t i = 0; i < value.size(); ++i)
    {
        const auto where = [&] { return path + "[" + std::to_string(i) + "]"; }; // a surface has thousands of them
        const Json &object = value[i];
        const auto end = object.is_object() ? object.find("EndExclusive") : object.end();
        const auto slots = object.is_object() ? object.find("Slots") : object.end();
        if (!object.is_object() || object.size() != 2 || end == object.end() || slots == object.end() ||
            !end->is_number_unsigned() || end->get<uint64_t>() > UINT32_MAX || !slots->is_array() || slots->empty() ||
            slots->size() > 4)
            return reader.Error(where(), "expected {EndExclusive, Slots: 1..4 slots}");
        PaintPalette palette;
        palette.end = end->get<uint32_t>();
        if (palette.end <= begin)
            return reader.Error(where(), "ends before it begins");
        begin = palette.end;
        for (const Json &slot : *slots)
        {
            if (!slot.is_number_unsigned() || slot.get<uint64_t>() >= kPaintSlots)
                return reader.Error(where(), "names no slot");
            const auto s = slot.get<uint8_t>();
            if (std::find(palette.slots.begin(), palette.slots.begin() + palette.count, s) !=
                palette.slots.begin() + palette.count)
                return reader.Error(where(), "names a slot twice");
            palette.slots[palette.count++] = s;
        }
        out.push_back(palette);
    }
}
} // namespace

std::optional<TerrainPaint> ParseTerrainPaint(std::string_view json, Report &report)
{
    Reader reader(report);
    Json root;
    if (!reader.Parse(json, root))
        return std::nullopt;
    TerrainPaint out;
    int version = 0;
    reader.Require(root, "$", {"Version", "HeightStrength", "Slots", "Surfaces"});
    reader.Object(root, "$", [&](const std::string &key, const Json &value, const std::string &path) {
        if (key == "Version")
        {
            if (reader.Int(value, path, version) && version != 2)
                reader.Error(path, "unknown version " + std::to_string(version));
            return true;
        }
        if (key == "HeightStrength")
        {
            if (reader.Float(value, path, out.height_strength) &&
                !(out.height_strength >= 0.0f && out.height_strength <= 1.0f))
                reader.Error(path, "outside 0..1");
            return true;
        }
        if (key == "Slots")
        {
            if (!value.is_array() || value.size() != kPaintSlots)
                return reader.Error(path, "expected 16 slots"), true;
            for (size_t i = 0; i < kPaintSlots; ++i)
                ReadSlot(reader, value[i], path + "[" + std::to_string(i) + "]", out.slots[i]);
            return true;
        }
        return key == "Surfaces";
    });
    if (!report.errors.empty())
        return std::nullopt;
    reader.Object(
        root["Surfaces"], "$.Surfaces", [&](const std::string &name, const Json &value, const std::string &path) {
            const size_t errors = report.errors.size();
            PaintSurface surface;
            reader.Require(value, path, {"Signature", "WeightHash", "Palettes"});
            reader.Object(value, path, [&](const std::string &key, const Json &field, const std::string &child) {
                if (key == "Signature" || key == "WeightHash")
                {
                    std::string &digest = key == "Signature" ? surface.signature : surface.weight_hash;
                    if (reader.String(field, child, digest) && !Digest(digest))
                        reader.Error(child, "not a SHA-256 in upper-case hex");
                    return true;
                }
                if (key == "Palettes")
                    return ReadPalettes(reader, field, child, surface.palettes), true;
                return false;
            });
            if (report.errors.size() != errors)
                return true;
            std::string lower = name;
            std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            if (!out.surfaces.emplace(std::move(lower), std::move(surface)).second)
                reader.Error(path, "names a surface twice");
            return true;
        });
    return out;
}
} // namespace storm::scene_data
