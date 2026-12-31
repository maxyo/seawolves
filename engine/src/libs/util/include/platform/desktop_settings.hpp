#pragma once

// What the player keeps on desktop: the engine's own settings (what the player says of himself, one JSON object), the
// list of games (game_library.hpp) and each game's saves and settings (player_folders.hpp).

#include "desktop_folders.hpp"
#include "game_library.hpp"
#include "player_folders.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace storm::desktop
{
inline fs::path settingsFile(const BaseFolders &base)
{
    return base.config / kFolderName / "settings.json";
}

namespace detail
{
// The settings file's object; an empty one when there is no file yet.
inline nlohmann::json readSettings(const fs::path &settings)
{
    std::ifstream file(settings, std::ios::binary);
    if (!file)
    {
        if (!fs::exists(settings))
            return nlohmann::json::object();
        throw std::runtime_error("Cannot read " + settings.string());
    }
    try
    {
        auto json = nlohmann::json::parse(file);
        if (!json.is_object())
            throw std::runtime_error(settings.string() + " is not a JSON object");
        return json;
    }
    catch (const nlohmann::json::exception &error)
    {
        throw std::runtime_error(settings.string() + ": " + error.what());
    }
}
} // namespace detail

inline fs::path gamesFile(const BaseFolders &base)
{
    return base.config / kFolderName / "games.json";
}

// The game folder versions without a list of games kept here ("game"), empty when there is none.
inline fs::path formerGame(const fs::path &settings)
{
    const auto json = detail::readSettings(settings);
    const auto game = json.find("game");
    if (game == json.end())
        return {};
    if (!game->is_string())
        throw std::runtime_error(settings.string() + ": \"game\" is not a string");
    return storage::utf8Path(game->get<std::string>());
}

// Adds `game` as the one started last. A folder that cannot be played now is listed without a title; the launcher shows
// the entry with the reason.
inline void putLast(library::Library &games, const fs::path &game)
{
    library::Description description;
    try
    {
        description = library::describe(game);
    }
    catch (const library::NotPlayable &)
    {
    }
    library::put(games, game, description);
    games.last = game;
}

// The player's list of games as it is on disk; before there is one, the game a version without a list kept. Writes
// nothing.
inline library::Loaded loadGames(const BaseFolders &base)
{
    auto loaded = library::load(gamesFile(base), library::FolderKind::Absolute);
    const auto game = loaded.found ? fs::path() : formerGame(settingsFile(base)).lexically_normal();
    if (library::validFolder(game, library::FolderKind::Absolute))
        putLast(loaded.library, game);
    return loaded;
}

// Changes the list on disk, as another process may have left it since it was read here, and returns it. Throws when it
// is damaged or cannot be written: it then stays as it is.
inline library::Library changeGames(const BaseFolders &base, const std::function<void(library::Library &)> &change)
{
    const library::Lock lock(gamesFile(base));
    auto loaded = loadGames(base);
    if (!loaded.damaged.empty())
        throw std::runtime_error("The list is damaged and stays until the launcher sets it aside: " + loaded.damaged);
    change(loaded.library);
    library::save(gamesFile(base), loaded.library);
    return std::move(loaded.library);
}

// The folder below `<base.data>/seawolves` a game's saves are in; its settings are in the folder of that name in
// `config`.
inline library::PlayerFolders playerFolders(const BaseFolders &base)
{
    return {base.data / kFolderName, {}, {}};
}

// The names versions without the files `keys` gave the folder of this very game: its whole title's, a version in it
// included, and its build's while they knew no title of it.
inline std::vector<std::string> earlierNames(const library::GameKey &key, const std::string &build)
{
    if (key.title.empty())
        return {build};
    return {library::detail::hex64(hash::fnv1a(key.title)), build};
}

// The player's folders for `game`; the layers are the engine's (installed beside it), not the game's. `knownKey`: the
// key the list has the game under (library::Game::key), empty when it has none.
inline storage::Folders gameFolders(const BaseFolders &base, const fs::path &game, const std::string &knownKey = {})
{
    if (!game.is_absolute())
        throw std::invalid_argument("The game folder must be absolute: " + game.string());
    const auto settingsFile = storage::engineSettingsFile(game);
    if (!settingsFile)
        throw std::runtime_error(game.string() + " is not a game folder: it has no engine.ini or start.ini");
    const auto key = library::gameKey(game);
    const auto build = library::buildIdentity(game);
    const auto saves = library::playerFolder(playerFolders(base), knownKey, key.key, earlierNames(key, build));
    storage::Folders folders{game,
                             saves / "saves",
                             base.config / kFolderName / saves.filename(),
                             {"options", *settingsFile},
                             cacheFolder(base, build),
                             {},
                             {}};
    for (const auto *root : {&folders.saves, &folders.settings, &folders.cache})
        if (storage::inside(game, *root) || storage::inside(*root, game))
            throw std::runtime_error("The player's folder " + root->string() + " and the game folder " + game.string() +
                                     " overlap: the engine never writes into the game folder");
    return folders;
}

// Puts `game` in the list as the one started last, and its key in its folder and the list: a game whose key changes
// keeps its saves.
inline void rememberStart(const BaseFolders &base, const fs::path &game,
                          const std::function<void(const std::string &)> &warn)
{
    const auto key = library::gameKey(game);
    const auto earlier = earlierNames(key, library::buildIdentity(game));
    changeGames(base, [&](library::Library &games) {
        putLast(games, game);
        auto &entry = *library::find(games, game);
        entry.key = library::keepPlayerFolder(playerFolders(base), entry.key, key, warn, earlier);
    });
}

// The saves of games that are not on the list: each folder is as gameFolders names one.
inline std::vector<fs::path> otherSaves(const BaseFolders &base, const library::Library &games)
{
    std::vector<std::string> keys;
    for (const auto &game : games.games)
        keys.push_back(game.key);
    auto folders = library::otherFolders(playerFolders(base), keys);
    for (auto &folder : folders)
        folder /= "saves";
    std::erase_if(folders, [](const fs::path &saves) { return !fs::is_directory(saves); });
    return folders;
}

struct SetAside
{
    library::Library library; // the list there is now
    fs::path kept;            // where the damaged one is; empty: another process has set it aside before
};

inline SetAside setAsideDamagedGames(const BaseFolders &base)
{
    const library::Lock lock(gamesFile(base));
    auto loaded = loadGames(base);
    if (loaded.damaged.empty())
        return {std::move(loaded.library), {}};
    return {{}, library::setAside(gamesFile(base))};
}

// The player's name ("player_name", empty when unset) and what he owns of the store ("owned_apps": the app ids of
// add-ons and games the scripts ask about, none when unset). The engine has no store to ask: only the player can say.
struct PlayerSettings
{
    std::string name;
    std::vector<int32_t> ownedApps;
};

inline PlayerSettings playerSettings(const fs::path &settings)
{
    const auto json = detail::readSettings(settings);
    PlayerSettings player;
    if (const auto name = json.find("player_name"); name != json.end())
    {
        if (!name->is_string())
            throw std::runtime_error(settings.string() + ": \"player_name\" is not a string");
        player.name = name->get<std::string>();
    }
    if (const auto owned = json.find("owned_apps"); owned != json.end())
    {
        if (!owned->is_array())
            throw std::runtime_error(settings.string() + ": \"owned_apps\" is not a list of app ids");
        for (const auto &id : *owned)
        {
            if (!id.is_number_integer() || id.get<int64_t>() != static_cast<int32_t>(id.get<int64_t>()))
                throw std::runtime_error(settings.string() + ": \"owned_apps\" holds " + id.dump() + ", not an app id");
            player.ownedApps.push_back(static_cast<int32_t>(id.get<int64_t>()));
        }
    }
    return player;
}
} // namespace storm::desktop
