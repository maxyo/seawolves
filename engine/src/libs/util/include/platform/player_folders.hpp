#pragma once

// Which folder a game's saves and settings are in. Each such folder says in its file `keys` which games' it is, by every
// key (gameKey) they have been known under: a game keeps its folder when its key changes (its scripts are given a title,
// a game without one is updated). engine/README.md, "Where files live".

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
    // The one folder of the versions that had a single game, and its saves (empty: there was no such version). It is the
    // first game's that asks: the installed one's, which had it until then.
    fs::path former, formerSaves;
};

struct Keys
{
    std::vector<std::string> keys;
    std::optional<int64_t> before; // the former folder: its saves up to this time (seconds) may be of other games too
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
    fs::create_directories(folder);
    durable::replace(keysFile(folder), json.dump() + '\n');
}

namespace detail
{
inline bool has(const std::optional<Keys> &keys, const std::string &key)
{
    return keys && std::find(keys->keys.begin(), keys->keys.end(), key) != keys->keys.end();
}

// The folder that is the game's of this key; empty: none. A folder is also its name's key's: those made before `keys`.
inline fs::path holder(const PlayerFolders &folders, const std::string &key)
{
    if (key.empty())
        return {};
    if (!folders.former.empty() && has(readKeys(folders.former), key))
        return folders.former;
    if (!fs::is_directory(folders.folder))
        return {};
    std::vector<fs::path> each;
    for (const auto &entry : fs::directory_iterator(folders.folder))
        if (entry.is_directory() && isIdentity(entry.path().filename().string()))
            each.push_back(entry.path());
    std::sort(each.begin(), each.end());
    for (const auto &folder : each)
        if (has(readKeys(folder), key))
            return folder;
    const auto named = folders.folder / key;
    return std::find(each.begin(), each.end(), named) == each.end() ? fs::path() : named;
}
} // namespace detail

// The folder of the game with this key now. `known`: the key it had when its folder was last asked for, empty when none.
// Only looks; keepPlayerFolder makes the answer last.
inline fs::path playerFolder(const PlayerFolders &folders, const std::string &known, const std::string &key)
{
    if (auto folder = detail::holder(folders, known); !folder.empty())
        return folder;
    if (auto folder = detail::holder(folders, key); !folder.empty())
        return folder;
    if (!folders.former.empty() && !readKeys(folders.former))
        return folders.former;
    return folders.folder / key;
}

// The same, and the folder says so from now on. Returns the key the game is known by next time: `known` when its new key
// is another folder's already (warned of), so that it keeps the one it had.
inline std::string keepPlayerFolder(const PlayerFolders &folders, const std::string &known, const std::string &key,
                                 const std::function<void(const std::string &)> &warn)
{
    const auto folder = playerFolder(folders, known, key);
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
        return known;
    }
    if (!keys)
    {
        keys.emplace();
        if (folder != folders.former)
            keys->keys.push_back(folder.filename().string());
        else if (fs::is_directory(folders.formerSaves) && !fs::is_empty(folders.formerSaves))
            keys->before = std::chrono::duration_cast<std::chrono::seconds>(
                               std::chrono::system_clock::now().time_since_epoch())
                               .count();
    }
    if (!detail::has(keys, key))
        keys->keys.push_back(key);
    writeKeys(folder, *keys);
    return key;
}
} // namespace storm::library
