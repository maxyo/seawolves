#include "character_skins.hpp"

#include "file_name.hpp"
#include "istring.hpp"
#include "string_compare.hpp"
#include "texture_base_name.hpp"

#include <storm/scene_data/scene_data.hpp>

#include <spdlog/spdlog.h>

#include <algorithm>

namespace storm::location
{
namespace
{
const std::string kFolder = "resource\\skins\\";

void Tell(const std::string &file, const scene_data::Report &report)
{
    for (const std::string &error : report.errors)
        spdlog::error("character skins: {}: {}", file, error);
    for (const std::string &key : report.unknown_keys)
        spdlog::warn("character skins: {}: {} is not read", file, key);
}

std::string OwnerFolder(std::string_view owner)
{
    return kFolder + "characters\\" + std::string(owner) + '\\';
}
} // namespace

std::string CharacterSkins::Owner(std::string_view id, std::string_view heroModels) const
{
    const std::string_view model = heroModels.substr(0, heroModels.find(','));
    for (const std::string_view name : {id, model.substr(0, model.find('_'))})
        if (std::string owner = AsciiLower(std::string(name)); IsFileName(owner) && files_.exists(OwnerFolder(owner)))
            return owner;
    return {};
}

std::string CharacterSkins::CostumeItem(const std::string &owner, std::string_view item) const
{
    const std::string file = OwnerFolder(owner) + "outfits.json";
    if (item.empty() || !IsFileName(owner) || !files_.exists(file))
        return {};
    scene_data::Report report;
    const std::vector<std::string> items = scene_data::ParseCostumeItems(files_.read(file), report);
    Tell(file, report);
    const auto found = std::ranges::find_if(items, [&](const std::string &name) { return iEquals(name, item); });
    return found != items.end() ? *found : std::string();
}

std::string CharacterSkins::Catalogue(bool ofItem, std::string_view owner, std::string_view costumeItem) const
{
    if (!IsFileName(owner) || (!costumeItem.empty() && !IsFileName(costumeItem)))
        return {};
    if (ofItem)
        return kFolder + "items\\" + std::string(owner) + '\\';
    return OwnerFolder(owner) +
           (costumeItem.empty() ? "basic_clothes_skins\\" : "costume_skins\\" + std::string(costumeItem) + '\\');
}

std::optional<scene_data::SkinScheme> CharacterSkins::Scheme(const std::string &catalogue, std::string_view skin) const
{
    const std::string file = catalogue + std::string(skin) + "\\scheme.json";
    if (catalogue.empty() || !IsFileName(skin) || !files_.exists(file))
        return std::nullopt;
    scene_data::Report report;
    auto scheme = scene_data::ParseSkinScheme(files_.read(file), report);
    Tell(file, report);
    return scheme;
}

namespace
{
const std::map<std::string, std::string> *Fit(const scene_data::SkinScheme &scheme, std::string_view model)
{
    for (const auto &[name, textures] : scheme.models)
        if (iEquals(name, model))
            return &textures;
    return nullptr;
}
} // namespace

std::string CharacterSkins::Name(const std::string &catalogue, std::string_view skin, std::string_view model,
                                 const std::string &language) const
{
    const auto scheme = Scheme(catalogue, skin);
    if (!scheme || (!model.empty() && !Fit(*scheme, model)))
        return {};
    for (const std::string &tongue : {AsciiLower(language), std::string("english")})
        if (const auto name = scheme->names.find(tongue); name != scheme->names.end())
            return name->second;
    return std::string(skin);
}

std::optional<std::map<std::string, std::string>> CharacterSkins::Textures(const std::string &catalogue,
                                                                           std::string_view skin,
                                                                           std::string_view model) const
{
    const auto scheme = Scheme(catalogue, skin);
    if (!scheme)
    {
        spdlog::error("character skins: {}{} is not there", catalogue, skin);
        return std::nullopt;
    }
    const auto *fit = Fit(*scheme, model);
    if (!fit)
        return std::nullopt; // the character has other models too: its own look then
    std::map<std::string, std::string> replaced;
    for (const auto &[texture, picture] : *fit)
    {
        std::string file = catalogue + std::string(skin) + '\\' + picture;
        if (!IsFileName(picture) || !files_.exists(file))
        {
            spdlog::error("character skins: {} is missing", file);
            return std::nullopt;
        }
        replaced[geometry::TextureBaseName(texture)] = std::move(file);
    }
    return replaced;
}

CharacterSkins::Wardrobe CharacterSkins::Wearing(const std::string &owner, std::string_view item) const
{
    const std::string costume = CostumeItem(owner, item);
    return {Catalogue(false, owner, costume), costume.empty() ? "skin" : "costumeSkins." + costume};
}

} // namespace storm::location
