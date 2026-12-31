#pragma once

// The games an application keeps in its own storage (Android): copied there by its import, listed in one games.json
// (game_library.hpp), each with a folder of the player's own (player_folders.hpp). engine/README.md, "Where files
// live".

#include "game_library.hpp"
#include "player_folders.hpp"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace storm::library
{
struct AppGames
{
    fs::path user; // the engine's private folder: the list, the saves, the logs
    fs::path root; // where the games are; empty while the storage is away

    fs::path list() const
    {
        return user / "games.json";
    }
    PlayerFolders players() const
    {
        return {user / "games", user, user / "SaveData"};
    }
};

using Warn = std::function<void(const std::string &)>;

namespace detail
{
// Reads out of the game's folder what the list keeps of it; true when the entry changed.
inline bool readEntry(const AppGames &games, Library &library, const fs::path &name, const Warn &warn)
{
    const auto folder = games.root / name;
    const auto *known = find(library, name);
    const auto before = known ? std::optional(*known) : std::nullopt;
    auto &game = put(library, name, describe(folder));
    game.key = keepPlayerFolder(games.players(), game.key, gameKey(folder).key, warn);
    game.build = buildIdentity(folder);
    return !before || before->title != game.title || before->version != game.version || before->key != game.key ||
           before->build != game.build;
}

inline Library loaded(const AppGames &games)
{
    auto loaded = load(games.list(), FolderKind::Name);
    if (!loaded.damaged.empty())
        throw std::runtime_error("The list of games is damaged: " + loaded.damaged);
    return std::move(loaded.library);
}

inline Game &entry(Library &library, const std::string &name)
{
    auto *game = find(library, storage::utf8Path(name));
    if (!game)
        throw std::runtime_error("The list has no game " + name);
    return *game;
}
} // namespace detail

// The list as the storage is: a game that is there without an entry (put there before there was a list, or an import
// or a removal that was cut short) gets one, a damaged list is set aside and made anew. While the storage is away the
// list is only read. `added`: this one becomes the one started last.
inline Library refresh(const AppGames &games, const Warn &warn, const std::string &added = {})
{
    const Lock lock(games.list());
    auto loaded = load(games.list(), FolderKind::Name);
    if (games.root.empty() || !fs::is_directory(games.root))
    {
        if (!loaded.damaged.empty())
            warn("The list of games is damaged: " + loaded.damaged);
        return std::move(loaded.library);
    }
    if (!loaded.damaged.empty())
        warn("The list of games was damaged and is made anew: " + loaded.damaged + "; kept as " +
             setAside(games.list()).string());
    auto &library = loaded.library;
    std::vector<fs::path> names;
    for (const auto &child : fs::directory_iterator(games.root))
        if (isAppGame(utf8Text(child.path().filename())) && child.is_directory() && !child.is_symlink() &&
            !find(library, child.path().filename()))
            names.push_back(child.path().filename());
    std::sort(names.begin(), names.end()); // "game" first: the former saves are its
    bool changed = false;
    for (const auto &name : names)
        try
        {
            describe(games.root / name);
            changed |= detail::readEntry(games, library, name, warn);
        }
        catch (const NotPlayable &error)
        {
            warn(std::string("Not a game: ") + error.what());
        }
    if (!added.empty())
    {
        library.last = detail::entry(library, added).folder;
        changed = true;
    }
    else if (library.last.empty() && !library.games.empty())
    {
        library.last = library.games.front().folder;
        changed = true;
    }
    if (changed)
        save(games.list(), library);
    return std::move(library);
}

inline Library select(const AppGames &games, const std::string &name)
{
    const Lock lock(games.list());
    auto library = detail::loaded(games);
    library.last = detail::entry(library, name).folder;
    save(games.list(), library);
    return library;
}

// Before each start of a game: its files may have changed since it was added. Throws NotPlayable.
inline Library prepare(const AppGames &games, const std::string &name, const Warn &warn)
{
    const Lock lock(games.list());
    auto library = detail::loaded(games);
    const auto folder = detail::entry(library, name).folder;
    if (detail::readEntry(games, library, folder, warn) || library.last != folder)
    {
        library.last = folder;
        save(games.list(), library);
    }
    return library;
}

inline Library measured(const AppGames &games, const std::string &name, uint64_t bytes)
{
    const Lock lock(games.list());
    auto library = detail::loaded(games);
    detail::entry(library, name).bytes = bytes;
    save(games.list(), library);
    return library;
}

struct Removed
{
    Library library;
    std::string build; // whose caches nothing needs now; empty: another game is the same build
};

// Takes the game off the list; its folder is then the import's to remove. The player's folder stays.
inline Removed forget(const AppGames &games, const std::string &name)
{
    const Lock lock(games.list());
    Removed removed{detail::loaded(games), {}};
    const auto game = detail::entry(removed.library, name);
    remove(removed.library, game.folder);
    if (removed.library.last.empty() && !removed.library.games.empty())
        removed.library.last = removed.library.games.front().folder;
    save(games.list(), removed.library);
    if (std::none_of(removed.library.games.begin(), removed.library.games.end(),
                     [&](const Game &other) { return other.build == game.build; }))
        removed.build = game.build;
    return removed;
}

// The name a newly read copy gets, which nothing has; or the game of the same build that is there already.
struct Admission
{
    std::string name, same;
};

inline Admission admission(const AppGames &games, const fs::path &copy)
{
    const Lock lock(games.list());
    const auto library = detail::loaded(games);
    const auto build = buildIdentity(copy);
    for (const auto &game : library.games)
        if (game.build == build && fs::is_directory(games.root / game.folder))
            return {{}, utf8Text(game.folder)};
    const auto first = std::string(kAppGame) + '-' + gameKey(copy).key;
    auto name = first;
    const auto taken = [&] {
        return fs::symlink_status(games.root / name).type() != fs::file_type::not_found ||
               std::any_of(library.games.begin(), library.games.end(),
                           [&](const Game &game) { return game.folder == name; });
    };
    for (int number = 2; taken(); ++number)
        name = first + '-' + std::to_string(number);
    return {name, {}};
}

// What the game's process needs of the one started last.
struct Selected
{
    fs::path game, player;
    std::string build, title;
    // The saves of the versions with one game, and until when: they may be this game's, whose own folder is another.
    std::optional<std::pair<fs::path, int64_t>> former;
};

inline std::optional<Selected> selected(const AppGames &games)
{
    auto library = detail::loaded(games);
    if (library.last.empty())
        return std::nullopt;
    const auto &game = *find(library, library.last);
    const auto players = games.players();
    Selected selected{games.root / game.folder, playerFolder(players, game.key, game.key), game.build, game.title, {}};
    if (selected.player != players.former)
        if (const auto keys = readKeys(players.former); keys && keys->before)
            selected.former.emplace(players.formerSaves, *keys->before);
    return selected;
}
} // namespace storm::library
