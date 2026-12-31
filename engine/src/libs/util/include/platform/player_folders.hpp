#pragma once

// Which folder a game's saves and settings are in. Each such folder says in its file `keys` which games' it is, by
// every key (gameKey) they have been known under: a game keeps its folder when its key changes (its scripts are given a
// title, a game without one is updated). engine/README.md, "Where files live".

#include "durable_file.hpp"
#include "game_identity.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace storm::library
{
struct PlayerFolders
{
    fs::path folder; // one folder per game in it, first named by the game's key
    // The one folder of the versions that had a single game, and its saves (empty: there was no such version). It is
    // the first game's that asks: the installed one's, which had it until then.
    fs::path former, formerSaves;
};

struct Keys
{
    std::vector<std::string> keys;
    std::optional<int64_t> before; // the former folder: its saves up to this time (seconds) may be of other games too
    std::string title;             // UTF-8, what the player knows the game by when no list has it; may be empty
};

inline fs::path keysFile(const fs::path &folder)
{
    return folder / "keys";
}

// None when the folder has no such file, or a damaged one (`damaged`: why): it must not keep every game from starting,
// and a folder is found by its name too.
inline std::optional<Keys> readKeys(const fs::path &folder, std::string *damaged = nullptr)
{
    const auto file = keysFile(folder);
    if (!fs::exists(file))
        return std::nullopt;
    try
    {
        const auto json = nlohmann::json::parse(detail::fileText(file));
        Keys keys;
        keys.keys = json.at("keys").get<std::vector<std::string>>();
        if (!std::all_of(keys.keys.begin(), keys.keys.end(), isIdentity))
            throw std::runtime_error("a key is not one");
        if (const auto before = json.find("before"); before != json.end())
            keys.before = before->get<int64_t>();
        keys.title = json.value("title", std::string());
        return keys;
    }
    catch (const std::exception &error)
    {
        if (damaged)
            *damaged = file.string() + ": " + error.what();
        return std::nullopt;
    }
}

inline void writeKeys(const fs::path &folder, const Keys &keys)
{
    nlohmann::json json{{"keys", keys.keys}};
    if (keys.before)
        json["before"] = *keys.before;
    if (!keys.title.empty())
        json["title"] = keys.title;
    fs::create_directories(folder);
    durable::replace(keysFile(folder), json.dump() + '\n');
}

namespace detail
{
inline bool has(const std::optional<Keys> &keys, const std::string &key)
{
    return keys && std::find(keys->keys.begin(), keys->keys.end(), key) != keys->keys.end();
}

// The folders of games in `folders.folder`, in the order of their names.
inline std::vector<fs::path> each(const PlayerFolders &folders)
{
    std::vector<fs::path> found;
    if (fs::is_directory(folders.folder))
        for (const auto &entry : fs::directory_iterator(folders.folder))
            if (entry.is_directory() && isIdentity(entry.path().filename().string()))
                found.push_back(entry.path());
    std::sort(found.begin(), found.end());
    return found;
}

// The folder that is the game's of this key; empty: none. A folder is also its name's key's: those made before `keys`.
inline fs::path holder(const PlayerFolders &folders, const std::string &key)
{
    if (key.empty())
        return {};
    if (!folders.former.empty() && has(readKeys(folders.former), key))
        return folders.former;
    const auto all = each(folders);
    for (const auto &folder : all)
        if (has(readKeys(folder), key))
            return folder;
    const auto named = folders.folder / key;
    return std::find(all.begin(), all.end(), named) == all.end() ? fs::path() : named;
}

// Those of the names that are folders of games.
inline std::vector<fs::path> named(const PlayerFolders &folders, const std::vector<std::string> &names)
{
    std::vector<fs::path> found;
    for (const auto &name : names)
        if (const auto folder = folders.folder / name; isIdentity(name) && fs::is_directory(folder) &&
                                                       std::find(found.begin(), found.end(), folder) == found.end())
            found.push_back(folder);
    return found;
}
} // namespace detail

// The folder of the game with this key now. `known`: the key it had when its folder was last asked for, empty when
// none. `earlier`: the names versions before `keys` gave the folder of this very game, the likeliest first; its own
// folder goes before one it would share by its key. Only looks; keepPlayerFolder makes the answer last.
inline fs::path playerFolder(const PlayerFolders &folders, const std::string &known, const std::string &key,
                             const std::vector<std::string> &earlier = {})
{
    if (auto folder = detail::holder(folders, known); !folder.empty())
        return folder;
    if (const auto own = detail::named(folders, earlier); !own.empty())
        return own.front();
    if (auto folder = detail::holder(folders, key); !folder.empty())
        return folder;
    if (!folders.former.empty() && !readKeys(folders.former))
        return folders.former;
    return folders.folder / key;
}

// The same, and the folder says so from now on. Returns the key the game is known by next time: the one it had, or its
// folder's name, when its new key is another folder's already (warned of), so that each game keeps its own.
inline std::string keepPlayerFolder(const PlayerFolders &folders, const std::string &known, const GameKey &game,
                                    const std::function<void(const std::string &)> &warn,
                                    const std::vector<std::string> &earlier = {})
{
    const auto &key = game.key;
    const auto folder = playerFolder(folders, known, key, earlier);
    for (const auto &other : detail::named(folders, earlier))
        if (known.empty() && other != folder)
            warn("The game keeps its saves in " + folder.string() + "; an earlier version kept saves of it in " +
                 other.string() + " too, which stay there");
    std::string damaged;
    auto keys = readKeys(folder, &damaged);
    if (detail::has(keys, key))
        return key;
    if (!damaged.empty())
        warn("The keys of a game's folder are damaged and written anew: " + damaged);
    if (const auto other = detail::holder(folders, key); !other.empty() && other != folder)
    {
        warn("The game keeps its saves in " + folder.string() + "; those in " + other.string() +
             " are of a game with its present title");
        return known.empty() ? folder.filename().string() : known;
    }
    if (!keys)
    {
        keys.emplace();
        if (folder != folders.former)
            keys->keys.push_back(folder.filename().string());
        else if (fs::is_directory(folders.formerSaves) && !fs::is_empty(folders.formerSaves))
            keys->before =
                std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
                    .count();
    }
    if (!detail::has(keys, key))
        keys->keys.push_back(key);
    if (!game.title.empty())
        keys->title = game_texts::utf8(game.title);
    writeKeys(folder, *keys);
    return key;
}

// The folders that are of none of the games with these keys (as keepPlayerFolder returned them): of games that were
// removed, or came back under a title that does not lead to them.
inline std::vector<fs::path> otherFolders(const PlayerFolders &folders, const std::vector<std::string> &keys)
{
    std::vector<fs::path> owned, others;
    for (const auto &key : keys)
        owned.push_back(playerFolder(folders, key, key));
    auto all = detail::each(folders);
    if (!folders.former.empty() && readKeys(folders.former))
        all.insert(all.begin(), folders.former);
    for (const auto &folder : all)
        if (std::find(owned.begin(), owned.end(), folder) == owned.end())
            others.push_back(folder);
    return others;
}
} // namespace storm::library
