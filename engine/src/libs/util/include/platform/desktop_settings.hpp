#pragma once

// The engine's own settings on desktop: what the player says of himself. One JSON object in the per-user settings
// folder; the games are a file of their own there (game_library.hpp).

#include "desktop_folders.hpp"
#include "game_library.hpp"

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
