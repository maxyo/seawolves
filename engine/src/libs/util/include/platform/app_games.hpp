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
// What the list keeps of a game, and the key of its scripts now.
struct Read
{
    Description description;
    GameKey key;
    std::string build;
};

// Throws NotPlayable.
inline Read read(const fs::path &folder)
{
    auto description = describe(folder);
    try
    {
        return {std::move(description), gameKey(folder), buildIdentity(folder)};
    }
    catch (const std::exception &error)
    {
        throw NotPlayable(Refusal::Unreadable, error.what());
    }
}

// True when the entry changed. The player's folder is written before the list is: a list never names a key no folder
// has.
inline bool putRead(const AppGames &games, Library &library, const fs::path &name, const Read &read, const Warn &warn)
{
    const auto *known = find(library, name);
    const auto before = known ? std::optional(*known) : std::nullopt;
    auto &game = put(library, name, read.description);
    game.build = read.build;
    game.key = keepPlayerFolder(games.players(), game.key, read.key, warn);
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

// The list as `refresh` found it.
struct Refreshed
{
    Library library;
    // Games that are there and cannot be read: not in the list, tried again at the next refresh.
    std::vector<std::pair<fs::path, Refusal>> unreadable;
    // Why the list on disk is not this one (a full disk); empty: it is. Nothing of it is lost: the next refresh finds
    // the same games.
    std::string unsaved;
};

// The list as the storage is: a game that is there without an entry (put there before there was a list, or an import
// or a removal that was cut short) gets one, a damaged list is set aside and made anew. While the storage is away the
// list is only read. `added`: this one becomes the one started last; throws when that cannot be saved.
inline Refreshed refresh(const AppGames &games, const Warn &warn, const std::string &added = {})
{
    Refreshed now;
    auto &library = now.library;
    const auto writing = [&](const auto &write) {
        try
        {
            write();
        }
        catch (const std::exception &error)
        {
            if (!added.empty())
                throw;
            warn(std::string("The list of games is not saved: ") + error.what());
            now.unsaved = error.what();
        }
    };
    std::optional<Lock> lock;
    writing([&] { lock.emplace(games.list()); });
    auto loaded = load(games.list(), FolderKind::Name);
    library = std::move(loaded.library);
    if (games.root.empty() || !fs::is_directory(games.root))
    {
        if (!loaded.damaged.empty())
            warn("The list of games is damaged: " + loaded.damaged);
        now.unsaved.clear(); // there was nothing to save
        return now;
    }
    if (!loaded.damaged.empty() && lock)
        writing([&] {
            warn("The list of games was damaged and is made anew: " + loaded.damaged + "; kept as " +
                 setAside(games.list()).string());
        });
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
            const auto read = detail::read(games.root / name);
            if (!lock)
                put(library, name, read.description); // shown, not kept
            else
                writing([&] { changed |= detail::putRead(games, library, name, read, warn); });
        }
        catch (const NotPlayable &error)
        {
            warn(std::string("Not a game: ") + error.what());
            if (error.refusal == Refusal::Unreadable)
                now.unreadable.emplace_back(name, error.refusal);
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
    // A list without the player's folders of its games on disk would name keys no folder has.
    if (changed && now.unsaved.empty())
        writing([&] { save(games.list(), library); });
    return now;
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
    if (detail::putRead(games, library, folder, detail::read(games.root / folder), warn) || library.last != folder)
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

// Takes the game off the list; its folder is then the import's to remove. The player's folder stays. One that is there
// and cannot be read is on no list and may go too.
inline Removed forget(const AppGames &games, const std::string &name)
{
    const Lock lock(games.list());
    Removed removed{detail::loaded(games), {}};
    if (isAppGame(name) && !find(removed.library, storage::utf8Path(name)) && fs::is_directory(games.root / name))
        return removed;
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

// Saves that are not the chosen game's by its list, and may be the player's of it all the same.
struct OtherSaves
{
    fs::path saves;
    std::optional<int64_t> until; // only those changed up to this time, seconds: later ones are another game's
    std::string title;            // of the game they were made in, UTF-8; empty: it is not known
};

// What the game's process needs of the one started last.
struct Selected
{
    fs::path game, player;
    std::string build, title;
    // First the saves of the versions with one game, unless they are this game's own; then each folder of a game that
    // is not on the list.
    std::vector<OtherSaves> others;
};

inline std::optional<Selected> selected(const AppGames &games)
{
    auto library = detail::loaded(games);
    if (library.last.empty())
        return std::nullopt;
    const auto &game = *find(library, library.last);
    const auto players = games.players();
    Selected selected{games.root / game.folder, playerFolder(players, game.key, game.key), game.build, game.title, {}};
    std::vector<std::string> keys;
    for (const auto &each : library.games)
        keys.push_back(each.key);
    const auto others = otherFolders(players, keys);
    const bool formerOther = !others.empty() && others.front() == players.former;
    if (const auto former = readKeys(players.former);
        former && !formerOther && selected.player != players.former && former->before)
        selected.others.push_back({players.formerSaves, *former->before, {}});
    for (const auto &folder : others)
    {
        const auto read = readKeys(folder);
        selected.others.push_back({folder / "SaveData", {}, read ? read->title : std::string()});
    }
    return selected;
}
} // namespace storm::library
