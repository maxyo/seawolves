// The skins of characters: a skin's scheme.json and a character's outfits.json.
#include "json_reader.hpp"

namespace storm::scene_data
{
namespace
{
using detail::Json;
using detail::Reader;

void ReadStrings(Reader &reader, const Json &value, const std::string &path, std::map<std::string, std::string> &out)
{
    reader.Object(value, path, [&](const std::string &key, const Json &text, const std::string &at) {
        if (std::string read; reader.String(text, at, read))
            out[key] = std::move(read);
        return true;
    });
}
} // namespace

std::optional<SkinScheme> ParseSkinScheme(std::string_view json, Report &report)
{
    Reader reader(report);
    Json root;
    if (!reader.Parse(json, root))
        return std::nullopt;
    SkinScheme scheme;
    reader.Object(root, "$", [&](const std::string &key, const Json &value, const std::string &path) {
        if (key == "names")
            ReadStrings(reader, value, path, scheme.names);
        else if (key == "models")
            reader.Object(value, path, [&](const std::string &model, const Json &fit, const std::string &child) {
                auto &textures = scheme.models[model];
                reader.Object(fit, child, [&](const std::string &field, const Json &files, const std::string &at) {
                    if (field != "textures")
                        return false;
                    ReadStrings(reader, files, at, textures);
                    return true;
                });
                return true;
            });
        else
            return key == "blocked" || key == "meta"; // whether the player may choose it: its scripts read them
        return true;
    });
    return scheme;
}

std::vector<std::string> ParseCostumeItems(std::string_view json, Report &report)
{
    Reader reader(report);
    std::vector<std::string> items;
    Json root;
    if (reader.Parse(json, root))
        reader.Object(root, "$", [&](const std::string &key, const Json &value, const std::string &path) {
            return key == "costume_items" && (reader.StringList(value, path, items), true);
        });
    return items;
}

} // namespace storm::scene_data
