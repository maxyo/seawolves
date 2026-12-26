// The engine's changes to a data file of a game: weather/data/games/<game profile's key>/<the file's path>.
#include "json_reader.hpp"

#include "sha256.hpp"

#include <algorithm>

namespace storm::scene_data
{
namespace
{
using detail::Json;
using detail::Reader;

// An error for each change that would not replace a value of the same kind: it would add a key nobody reads.
void RequireReplaces(Reader &reader, const Json &changes, const Json &game, const std::string &path)
{
    if (!changes.is_object())
    {
        const bool same = changes.is_number() ? game.is_number() : changes.type() == game.type();
        if (!same || (changes.is_array() && changes.size() != game.size()))
            reader.Error(path, "the game's value is of another kind");
        return;
    }
    if (!game.is_object())
        return reader.Error(path, "the game has no such object");
    for (const auto &[key, value] : changes.items())
    {
        const std::string child = path + "." + key;
        if (game.contains(key))
            RequireReplaces(reader, value, game.at(key), child);
        else
            reader.Error(child, "the game's file has no such key");
    }
}
} // namespace

std::optional<std::string> AdjustGameData(std::string_view game_json, std::string_view adjustment, Report &report)
{
    Reader reader(report);
    Json root, game;
    if (!reader.Parse(adjustment, root))
        return std::nullopt;
    std::vector<std::string> made_for;
    Json changes;
    reader.Require(root, "$", {"game_file_sha256", "changes"});
    reader.Object(root, "$", [&](const std::string &key, const Json &value, const std::string &path) {
        if (key == "game_file_sha256")
            reader.StringList(value, path, made_for);
        else if (key == "changes")
            changes = value;
        else
            reader.Error(path, "unknown key");
        return true;
    });
    if (!report.ok())
        return std::nullopt;

    Sha256 digest;
    digest.Add({reinterpret_cast<const uint8_t *>(game_json.data()), game_json.size()});
    if (std::ranges::find(made_for, digest.Finish()) == made_for.end() || !reader.Parse(game_json, game))
        return std::nullopt;
    RequireReplaces(reader, changes, game, "$.changes");
    if (!report.ok())
        return std::nullopt;
    game.merge_patch(changes);
    return game.dump();
}

} // namespace storm::scene_data
