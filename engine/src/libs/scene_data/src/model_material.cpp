// Per-model sidecar materials: Resource/Models/**/<model>.json next to <model>.gm.
#include "json_reader.hpp"
#include "string_compare.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace storm::scene_data
{
namespace
{
using detail::Json;
using detail::Reader;

bool ReadLayerField(Reader &reader, ModelMaterial &material, const std::string &key, const Json &value,
                    const std::string &path)
{
    // r_albedo_texture, g_normal_texture, b_rma_texture, r_tiling ...
    if (key.size() < 3 || key[1] != '_')
        return false;
    const size_t index = key[0] == 'r' ? 0 : key[0] == 'g' ? 1 : key[0] == 'b' ? 2 : 3;
    if (index == 3)
        return false;
    LayerTextures &layer = material.layers[index];
    const std::string field = key.substr(2);
    if (field == "albedo_texture")
        reader.String(value, path, layer.albedo);
    else if (field == "normal_texture")
        reader.String(value, path, layer.normal);
    else if (field == "rma_texture")
        reader.String(value, path, layer.rma);
    else if (field == "tiling")
        reader.Float(value, path, layer.tiling);
    else
        return false;
    return true;
}

void ReadFonar(Reader &reader, const Json &object, const std::string &path, Fonar &fonar)
{
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        if (key == "halo_color")
            return reader.Color(value, child, fonar.halo_color), true;
        if (key == "offset")
            return reader.Floats(value, child, fonar.offset), true;
        float *field = key == "halo_size"         ? &fonar.halo_size
                       : key == "halo_intensity"  ? &fonar.halo_intensity
                       : key == "flare_intensity" ? &fonar.flare_intensity
                       : key == "flare_size"      ? &fonar.flare_size
                       : key == "max_distance"    ? &fonar.max_distance
                       : key == "flare_distance"  ? &fonar.flare_distance
                                                  : nullptr;
        if (!field)
            return false;
        reader.Float(value, child, *field);
        return true;
    });
}

// The atlas transform of "uv_region": `from` mapped onto `to` per axis. A degenerate or mirrored rectangle is an error
// (Caribbean Legend drops it too): the colour texture keeps the model's coordinates.
void ReadUvRegion(Reader &reader, const Json &object, const std::string &path, std::optional<std::array<float, 4>> &out)
{
    std::array<float, 4> from{}, to{};
    std::optional<bool> read_from, read_to; // present: whether it read
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        if (key == "from")
            read_from = reader.Floats(value, child, from);
        else if (key == "to")
            read_to = reader.Floats(value, child, to);
        else
            return false;
        return true;
    });
    if (!read_from || !read_to)
        reader.Error(path, "needs both \"from\" and \"to\"");
    if (!read_from.value_or(false) || !read_to.value_or(false))
        return;
    const float su = (to[2] - to[0]) / (from[2] - from[0]), sv = (to[3] - to[1]) / (from[3] - from[1]);
    const std::array<float, 4> transform{su, sv, to[0] - su * from[0], to[1] - sv * from[1]};
    if (!(su > 0.0f) || !(sv > 0.0f) ||
        !std::all_of(transform.begin(), transform.end(), [](float f) { return std::isfinite(f); }))
    {
        reader.Error(path, "maps no rectangle onto a rectangle of the same orientation");
        return;
    }
    out = transform;
}

// "texture_presets": [{"id": <name>, "models": {<object>: {albedo_texture, uv_region, ao_texture, rma_texture,
// normal_texture}}}], the looks a placement may choose between.
void ReadTexturePresets(Reader &reader, const Json &value, const std::string &path,
                        std::map<std::string, std::map<std::string, PresetMaterial>> &out)
{
    if (!value.is_array())
    {
        reader.Error(path, "is not a list");
        return;
    }
    for (size_t i = 0; i < value.size(); ++i)
    {
        const std::string item = path + "[" + std::to_string(i) + "]";
        reader.Require(value[i], item, {"id"});
        std::string id;
        if (!value[i].is_object() || !value[i].contains("id") || !reader.String(value[i].at("id"), item + ".id", id))
            continue;
        if (out.contains(id))
        {
            reader.Error(item, "repeats the preset \"" + id + "\"");
            continue;
        }
        auto &preset = out[id];
        reader.Object(value[i], item, [&](const std::string &key, const Json &field, const std::string &child) {
            if (key == "id")
                return true;
            if (key != "models")
                return false;
            reader.Object(field, child, [&](const std::string &name, const Json &entry, const std::string &where) {
                PresetMaterial &material = preset[name];
                reader.Object(entry, where, [&](const std::string &map, const Json &file, const std::string &at) {
                    std::optional<std::string> *texture = map == "albedo_texture"   ? &material.albedo_texture
                                                          : map == "rma_texture"    ? &material.rma_texture
                                                          : map == "normal_texture" ? &material.normal_texture
                                                                                    : nullptr;
                    if (texture)
                    {
                        if (std::string text; reader.String(file, at, text))
                            *texture = text;
                    }
                    else if (map == "ao_texture")
                    {
                        if (file.is_null())
                            material.ao_texture.emplace(std::nullopt);
                        else if (std::string text; reader.String(file, at, text))
                            material.ao_texture.emplace(text);
                    }
                    else if (map == "uv_region")
                        ReadUvRegion(reader, file, at, material.albedo_uv);
                    else
                        return false;
                    return true;
                });
                return true;
            });
            return true;
        });
    }
}

void ReadMaterial(Reader &reader, const Json &object, const std::string &path, ModelMaterial &material)
{
    bool blends = false;
    TerrainBlending blending;
    // The game's floors: a blending edge of at least 1 cm and a depth of at least 1 mm.
    const auto blending_number = [&](const Json &value, const std::string &child, float &out, float least) {
        if (reader.Float(value, child, out) && !(out >= least))
        {
            reader.Error(child, "must be at least " + std::to_string(least));
            out = least;
        }
    };
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        float number = 0;
        if (key == "reflection")
            reader.Bool(value, child, material.reflection);
        else if (key == "alpha")
            reader.Bool(value, child, material.alpha);
        else if (key == "alpha_ccw")
            reader.Bool(value, child, material.alpha_ccw);
        else if (key == "shadow_cw")
        {
            // Caribbean Legend culls its sun shadow pass and this flips which faces cast; our casters draw both faces
            // (fx::Shadows::kCasterState), so the object casts either way.
            bool flipped = false;
            reader.Bool(value, child, flipped);
        }
        else if (key == "terrain_blending")
            reader.Bool(value, child, blends);
        else if (key == "terrain_blending_source")
            reader.Bool(value, child, material.terrain_source.emplace());
        else if (key == "terrain_blending_height")
            blending_number(value, child, blending.height, 0.01f);
        else if (key == "terrain_blending_depth")
            blending_number(value, child, blending.depth, 0.001f);
        else if (key == "terrain_blending_strength")
            blending_number(value, child, blending.strength, 0.0f);
        else if (key == "terrain_blending_noise")
            blending_number(value, child, blending.noise, 0.0f);
        else if (key == "terrain_blending_preserve_luminance")
            blending_number(value, child, blending.preserve_luminance, 0.0f);
        else if (key == "collision_class")
        {
            if (std::string collision_class; reader.String(value, child, collision_class))
            {
                material.floor = collision_class == "terrain";
                if (!material.floor && collision_class != "object")
                    reader.Error(child, "is neither \"object\" nor \"terrain\"");
            }
        }
        else if (key == "separate_lod_material")
            reader.Bool(value, child, material.separate_lod_material);
        else if (key == "point_shadow")
            reader.Bool(value, child, material.point_shadow);
        else if (key == "PointLight")
            reader.Bool(value, child, material.point_light);
        else if (key == "seabed")
            reader.Bool(value, child, material.seabed);
        else if (key == "shore_wetness")
            reader.Bool(value, child, material.shore_wetness);
        else if (key == "characters_wetness")
            reader.Bool(value, child, material.characters_wetness);
        else if (key == "layer_material")
            reader.Bool(value, child, material.layer_material);
        else if (key == "puddle_material")
            reader.Bool(value, child, material.puddle_material);
        else if (key == "puddle_mask_texture")
            reader.String(value, child, material.puddle_mask_texture);
        else if (key == "puddle_normal_texture")
            reader.String(value, child, material.puddle_normal_texture);
        else if (key == "rma_texture")
            reader.String(value, child, material.rma_texture);
        else if (key == "normal_texture")
            reader.String(value, child, material.normal_texture);
        else if (key == "material_packing")
        {
            // "ah_nra" is a name Caribbean Legend's files use and its engine does not know: it draws such a material
            // as an ordinary one, and so do we.
            if (std::string packing; reader.String(value, child, packing))
            {
                material.packed_normal = packing == "aa_nrm";
                if (!material.packed_normal && packing != "ah_nra")
                    reader.Error(child, "is neither \"aa_nrm\" nor \"ah_nra\"");
            }
        }
        else if (key == "albedo_texture")
            reader.String(value, child, material.albedo_texture);
        else if (key == "uv_region")
            ReadUvRegion(reader, value, child, material.albedo_uv);
        else if (key == "emission_texture")
            reader.String(value, child, material.emission_texture);
        else if (key == "mask_texture")
            reader.String(value, child, material.mask_texture);
        else if (key == "fonar")
            ReadFonar(reader, value, child, material.fonar.emplace());
        else if (key == "path_preset")
            reader.String(value, child, material.path_preset);
        else if (key == "animation")
            reader.String(value, child, material.animation);
        else if (key == "base_tiling")
            reader.Float(value, child, material.base_tiling);
        else if (key == "normal_strength")
            reader.Float(value, child, material.normal_strength);
        else if (key == "wdm_material")
            reader.Bool(value, child, material.wdm_material);
        else if (std::string *map = key == "ocean_mask"            ? &material.ocean_mask
                                    : key == "large_normal_map"    ? &material.large_normal_map
                                    : key == "medium_normal_map"   ? &material.medium_normal_map
                                    : key == "small_normal_map"    ? &material.small_normal_map
                                    : key == "foam_noise_map"      ? &material.foam_noise_map
                                    : key == "cloud_texture"       ? &material.cloud_texture
                                    : key == "cloud_noise_texture" ? &material.cloud_noise_texture
                                                                   : nullptr)
            reader.String(value, child, *map);
        else if (key == "emission" || key == "metallic" || key == "roughness")
        {
            if (reader.Float(value, child, number))
                (key == "emission"   ? material.emission
                 : key == "metallic" ? material.metallic
                                     : material.roughness) = number;
        }
        else
            return ReadLayerField(reader, material, key, value, child);
        return true;
    });
    if (blends)
        material.terrain_blending = blending;
    if (material.packed_normal && (material.normal_texture.empty() || !material.rma_texture.empty()))
    {
        reader.Error(path, "is packed as \"aa_nrm\", which takes a normal_texture and no rma_texture");
        material.packed_normal = false;
    }
}
} // namespace

ModelSidecar ParseModelSidecar(std::string_view json, Report &report)
{
    Reader reader(report);
    ModelSidecar sidecar;
    Json root;
    if (!reader.Parse(json, root))
        return sidecar;
    std::string light_group;
    reader.Object(root, "$", [&](const std::string &key, const Json &value, const std::string &path) {
        if (key == "lod")
        {
            if (!value.is_null())
                reader.Object(value, path, [&](const std::string &field, const Json &name, const std::string &child) {
                    if (field != "profile")
                        return false;
                    reader.String(name, child, sidecar.lod_profile);
                    return true;
                });
            return true;
        }
        if (key == "light_group")
        {
            reader.String(value, path, light_group);
            return true;
        }
        if (key == "text_locators")
        {
            detail::ReadTextLocators(reader, value, path, sidecar.text_locators);
            return true;
        }
        if (key == "decor_paint_atlas")
        {
            reader.String(value, path, sidecar.decor_paint_atlas);
            return true;
        }
        if (key == "texture_presets")
        {
            ReadTexturePresets(reader, value, path, sidecar.texture_presets);
            return true;
        }
        if (key != "models")
            return false;
        reader.Object(value, path, [&](const std::string &name, const Json &material, const std::string &child) {
            ReadMaterial(reader, material, child, sidecar.models[name]);
            return true;
        });
        return true;
    });
    for (auto &[name, material] : sidecar.models)
        if (material.fonar)
            material.light_group = light_group;
    return sidecar;
}

std::optional<std::string> MaterialTextureName(std::string_view path)
{
    constexpr std::string_view kResource = "resource\\", kTextures = "resource\\textures\\";
    std::string name(path);
    std::replace(name.begin(), name.end(), '/', '\\');
    const auto starts = [&](std::string_view prefix) {
        return name.size() >= prefix.size() &&
               std::equal(prefix.begin(), prefix.end(), name.begin(),
                          [](char a, char b) { return a == std::tolower(static_cast<unsigned char>(b)); });
    };
    if (!starts(kResource))
        return name.empty() ? std::nullopt : std::optional(name); // written relative to resource\textures
    if (!starts(kTextures) || name.size() == kTextures.size())
        return std::nullopt;
    return name.substr(kTextures.size());
}

std::optional<ModelMaterial> LodMaterial(const ModelMaterial *base, const ModelMaterial *own)
{
    if (own && own->separate_lod_material)
        return *own;
    if (!base)
        return std::nullopt;
    ModelMaterial material = *base;
    material.fonar.reset();
    material.point_light = false;
    material.point_shadow = true;
    return material;
}

bool RunningWaterStrip(float code)
{
    // The numbers of ff_river.sh: kinds 1 to 3 at -(4100 + kind), or packed with a speed within 10 below -8192; the
    // fraction, up to 3/8, is the impact.
    const float number = std::floor(-code + 0.5f);
    if (number >= 4101.0f && number <= 4103.0f)
        return true;
    return number >= 8193.0f && number <= 8192.0f + 4.0f * 20000.0f + 3.0f && std::fmod(number, 4.0f) > 0.0f;
}

float PlainStripFlow(std::span<const std::array<float, 2>> course)
{
    constexpr float kSpeed = 0.35f; // the one most of Caribbean Legend's strips name
    std::array<double, 2> mean{};
    for (const auto &point : course)
        for (size_t i = 0; i < 2; ++i)
            mean[i] += double(point[i]) / double(course.size());
    double rise = 0.0; // the height's covariance with v
    for (const auto &point : course)
        rise += (point[0] - mean[0]) * (point[1] - mean[1]);
    return rise > 0.0 ? -kSpeed : kSpeed;
}

std::vector<std::string> UndrawnMaterialKeys(const ModelMaterial &material, bool strip)
{
    std::vector<std::string> keys;
    for (const auto &[present, key] :
         {std::pair{material.reflection, "reflection"},
          {material.point_light, "PointLight"},
          {!material.animation.empty() && material.animation != "plant" && material.animation != "tent" && !strip,
           "animation"}})
        if (present)
            keys.emplace_back(key);
    return keys;
}

bool IsLightGroup(std::string_view group)
{
    static constexpr std::array<std::string_view, 20> kGroups{
        "light",          "candles",       "candles_medium", "chandeliers", "heaters",   "fireglows",    "torchlightes",
        "torchlightes_o", "fonar",         "lamp",           "handledlamp", "fonarwall", "ship_lantern", "blueteleport",
        "redteleport",    "greenteleport", "magsteleport",   "incas_light", "incas_sky", "outside"};
    return std::ranges::any_of(kGroups, [&](std::string_view g) { return storm::iEquals(g, group); });
}

} // namespace storm::scene_data
