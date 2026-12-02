// Resource/texture_library.json: the texture sets of grass, footprints, blood, blots, sails, ropes and flags.
#include "json_reader.hpp"

#include <algorithm>

namespace storm::scene_data
{
using detail::Json;
using detail::Reader;

namespace
{
constexpr std::array<std::string_view, static_cast<size_t>(TextureKind::Count)> kKindKeys = {
    "grass_preset", "footprint_preset", "blood_preset", "blot_preset", "sail_preset", "rope_preset", "flag_preset"};
}

std::string_view TextureKindKey(TextureKind kind)
{
    return kKindKeys[static_cast<size_t>(kind)];
}

TextureLibrary ParseTextureLibrary(std::string_view json, Report &report)
{
    Reader reader(report);
    TextureLibrary out;
    Json root;
    if (!reader.Parse(json, root))
        return out;
    reader.Object(root, "$", [&](const std::string &key, const Json &value, const std::string &path) {
        const auto kind = std::ranges::find(kKindKeys, key);
        if (kind == kKindKeys.end())
            return true; // a section of another layout
        auto &presets = out.kinds[static_cast<size_t>(kind - kKindKeys.begin())];
        reader.Object(value, path, [&](const std::string &name, const Json &preset, const std::string &at) {
            TexturePreset &maps = presets[name];
            reader.Object(preset, at, [&](const std::string &field, const Json &text, const std::string &where) {
                std::string *const target = field == "albedo_texture"   ? &maps.albedo
                                            : field == "rma_texture"    ? &maps.rma
                                            : field == "normal_texture" ? &maps.normal
                                                                        : nullptr;
                if (!target)
                    return false;
                reader.String(text, where, *target);
                return true;
            });
            return true;
        });
        return true;
    });
    return out;
}

const TexturePreset *DefaultPreset(const TextureLibrary &library, TextureKind kind)
{
    const auto &presets = library[kind];
    const auto found = presets.find("default");
    return found != presets.end() ? &found->second : nullptr;
}

} // namespace storm::scene_data
