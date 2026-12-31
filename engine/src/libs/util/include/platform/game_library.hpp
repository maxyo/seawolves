#pragma once

// The games the player has connected: a list kept in one JSON file, read by the launcher of every platform. The list
// only names folders; what a folder holds is asked of the folder (describe). engine/README.md, "Where files live".

#include "durable_file.hpp"
#include "game_identity.hpp"
#include "game_texts.hpp"
#include "jni_text.hpp"
#include "storage.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace storm::library
{
namespace fs = std::filesystem;

// What a list names its games by.
enum class FolderKind
{
    Absolute, // the player's own folder, wherever it is
    Name,     // one of the application's own folders of games (isAppGame): a list can never lead to anything else
};

struct Game
{
    fs::path folder; // identifies the entry
    // What the folder said last: an entry is shown by it while its folder is away (an unmounted disk).
    std::string title; // empty: the game names none
    std::string version;
    std::optional<uint64_t> bytes; // none: not counted yet
    std::string key;               // gameKey when it was last started or added; empty: never. player_folders.hpp
    std::string build;             // buildIdentity, of the application's own games; empty: not read
};

struct Library
{
    std::vector<Game> games; // in the order they were added
    fs::path last;           // the game started last; empty: none of them
};

inline Game *find(Library &library, const fs::path &folder)
{
    const auto found = std::find_if(library.games.begin(), library.games.end(),
                                    [&](const Game &game) { return game.folder == folder; });
    return found == library.games.end() ? nullptr : &*found;
}

inline std::string utf8Text(const fs::path &path)
{
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

// The folder names an application that copies games into its own storage gives them: "game" (the one of its versions
// with a single game), "game-<key>", "game-<key>-2" and on.
inline constexpr std::string_view kAppGame = "game";

inline bool isAppGame(std::string_view name)
{
    if (!name.starts_with(kAppGame))
        return false;
    name.remove_prefix(kAppGame.size());
    if (name.empty())
        return true;
    if (name[0] != '-' || !isIdentity(name.substr(1, 16)))
        return false;
    name.remove_prefix(17);
    return name.empty() || (name.size() > 1 && name.size() < 8 && name[0] == '-' &&
                            name.find_first_not_of("0123456789", 1) == name.npos);
}

inline bool validFolder(const fs::path &folder, FolderKind kind)
{
    if (kind == FolderKind::Absolute)
        return folder.is_absolute() && folder == folder.lexically_normal();
    return isAppGame(utf8Text(folder));
}

inline constexpr int kFormat = 1;

// The list `text` holds. Throws std::runtime_error saying what is wrong with it: nothing of a list that is not
// entirely valid is used.
inline Library parse(std::string_view text, FolderKind kind)
{
    const auto check = [](bool valid, const char *what) {
        if (!valid)
            throw std::runtime_error(what);
    };
    const auto folder = [&](const nlohmann::json &json) {
        check(json.is_string(), "a folder is not a text");
        const auto &name = json.get_ref<const std::string &>();
        check(name.find('\0') == name.npos, "a folder's name has a zero character");
        auto path = storage::utf8Path(name);
        check(validFolder(path, kind), "a folder is not one a list may name");
        return path;
    };
    try
    {
        const auto json = nlohmann::json::parse(text);
        check(json.is_object() && json.contains("format"), "not a list of games");
        check(json.at("format") == kFormat, "a list of an unknown format");
        Library library;
        const auto &games = json.at("games");
        check(games.is_array(), "\"games\" is not a list");
        for (const auto &entry : games)
        {
            Game game;
            game.folder = folder(entry.at("folder"));
            check(!find(library, game.folder), "a folder is named twice");
            game.title = entry.at("title").get<std::string>();
            game.version = entry.at("version").get<std::string>();
            if (const auto bytes = entry.find("bytes"); bytes != entry.end())
            {
                check(bytes->is_number_unsigned(), "a size is not a number of bytes");
                game.bytes = bytes->get<uint64_t>();
            }
            for (const auto &[name, value] : {std::pair("key", &game.key), std::pair("build", &game.build)})
                if (const auto identity = entry.find(name); identity != entry.end())
                {
                    *value = identity->get<std::string>();
                    check(isIdentity(*value), "a key or a build is not one");
                }
            library.games.push_back(std::move(game));
        }
        if (const auto last = json.find("last"); last != json.end())
        {
            library.last = folder(*last);
            check(find(library, library.last), "the last game is not in the list");
        }
        return library;
    }
    catch (const nlohmann::json::exception &error)
    {
        throw std::runtime_error(error.what());
    }
}

inline std::string serialised(const Library &library)
{
    auto games = nlohmann::json::array();
    for (const auto &game : library.games)
    {
        nlohmann::json entry{{"folder", utf8Text(game.folder)}, {"title", game.title}, {"version", game.version}};
        if (game.bytes)
            entry["bytes"] = *game.bytes;
        if (!game.key.empty())
            entry["key"] = game.key;
        if (!game.build.empty())
            entry["build"] = game.build;
        games.push_back(std::move(entry));
    }
    nlohmann::json json{{"format", kFormat}, {"games", std::move(games)}};
    if (!library.last.empty())
        json["last"] = utf8Text(library.last);
    return json.dump(2) + '\n';
}

// A list that several processes change is saved under its Lock.
inline void save(const fs::path &file, const Library &library)
{
    durable::replace(file, serialised(library));
}

// Held from the reading of a list to its saving, so that no change of another process is lost between the two.
class Lock
{
  public:
    explicit Lock(const fs::path &file) : lock_(beside(file))
    {
    }

  private:
    static fs::path beside(fs::path file)
    {
        fs::create_directories(file.parent_path());
        return file += ".lock";
    }
    durable::FileLock lock_;
};

struct Loaded
{
    Library library;
    bool found = false;  // there is a list
    std::string damaged; // why the list that is there is not used
};

// Only reads. A damaged list stays where it is until setAside.
inline Loaded load(const fs::path &file, FolderKind kind)
{
    if (!fs::exists(file))
        return {};
    std::ifstream in(file, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (!in)
        throw std::runtime_error("Cannot read " + file.string());
    try
    {
        return {parse(text, kind), true, {}};
    }
    catch (const std::runtime_error &error)
    {
        return {{}, true, file.string() + ": " + error.what()};
    }
}

// Keeps the damaged list as "<file>.damaged" ("….damaged-2" and on when there are earlier ones) and puts an empty one
// in its place. Returns where it is kept.
inline fs::path setAside(const fs::path &file)
{
    auto aside = file;
    aside += ".damaged";
    for (int number = 2; fs::exists(aside); ++number)
        (aside = file) += ".damaged-" + std::to_string(number);
    fs::copy_file(file, aside);
    save(file, {});
    return aside;
}

// Why a folder cannot be played.
enum class Refusal
{
    Missing,    // it is not there
    Unreadable, // it, or a file the game needs in it, cannot be read
    NotGame,
};

// What the launcher screen calls it (a game's `problem`).
inline const char *refusalName(Refusal refusal)
{
    switch (refusal)
    {
    case Refusal::Missing:
        return "missing";
    case Refusal::Unreadable:
        return "unreadable";
    case Refusal::NotGame:
        return "not_game";
    }
    return "";
}

struct NotPlayable : std::runtime_error
{
    NotPlayable(Refusal why, const std::string &what) : std::runtime_error(what), refusal(why)
    {
    }
    Refusal refusal;
};

struct Description
{
    std::string title; // UTF-8; empty: the scripts name none
    std::string version;
    std::string language; // "russian", ...; empty: the game names none
};

// Reads what the game in `folder` says of itself; throws NotPlayable. Only looks: the engine's own start checks the
// rest.
inline Description describe(const fs::path &folder)
{
    try
    {
        if (!fs::exists(folder))
            throw NotPlayable(Refusal::Missing, folder.string() + " is not there");
        const auto directory = [&](const char *name) {
            const auto path = fs::is_directory(folder) ? storage::child(folder, name) : folder / name;
            if (!fs::is_directory(path))
                throw NotPlayable(Refusal::NotGame, folder.string() + " has no " + name + " folder");
            return path;
        };
        directory("program");
        const auto resource = directory("resource");
        if (!storage::engineSettingsFile(folder))
            throw NotPlayable(Refusal::NotGame, folder.string() + " has no engine settings file");
        const auto title = gameTitle(folder);
        const auto ini = storage::contained(resource, fs::path("ini") / "texts" / "language.ini");
        return {game_texts::utf8(title.title), game_texts::utf8(title.version),
                game_texts::defaultLanguage(detail::fileText(ini))};
    }
    catch (const fs::filesystem_error &error)
    {
        throw NotPlayable(Refusal::Unreadable, error.what());
    }
}

// Adds the game in `folder`, or refreshes the entry the list has for it.
inline Game &put(Library &library, const fs::path &folder, const Description &description)
{
    auto *game = find(library, folder);
    if (!game)
        game = &library.games.emplace_back(Game{folder, {}, {}, {}, {}, {}});
    game->title = description.title;
    game->version = description.version;
    return *game;
}

inline void remove(Library &library, const fs::path &folder)
{
    std::erase_if(library.games, [&](const Game &game) { return game.folder == folder; });
    if (library.last == folder)
        library.last.clear();
}

// The bytes of the files below `folder`, symbolic links not followed; none when `stop` was set meanwhile. What cannot
// be listed is not counted.
inline std::optional<uint64_t> folderBytes(const fs::path &folder, const std::atomic<bool> &stop)
{
    uint64_t bytes = 0;
    for (const auto &entry : fs::recursive_directory_iterator(folder, fs::directory_options::skip_permission_denied))
    {
        if (stop)
            return std::nullopt;
        if (entry.is_regular_file() && !entry.is_symlink())
            bytes += entry.file_size();
    }
    return bytes;
}
} // namespace storm::library
