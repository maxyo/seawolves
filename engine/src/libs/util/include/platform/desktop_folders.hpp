#pragma once

// The desktop's folders: the game folder the player names and, per game, the player's own folders below the
// platform's per-user folders. engine/README.md, "Where files live".

#include "../fnv_hash.hpp"
#include "../hex.hpp"
#include "../istring.hpp"
#include "game_texts.hpp"
#include "path_fingerprint.hpp"
#include "storage.hpp"

#include <cstdint>
#include <fstream>
#include <functional>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace storm::desktop
{
namespace fs = std::filesystem;

struct BaseFolders
{
    fs::path config; // settings
    fs::path data;   // saves
    fs::path cache;  // what can be made again
    fs::path state;  // logs
};

inline constexpr char kFolderName[] = "seawolves";

// `environment` reads a variable: nullptr when it is not set.
inline BaseFolders baseFolders(const std::function<const char *(const char *)> &environment)
{
#if defined(__linux__)
    // The XDG Base Directory Specification: an unset or empty variable means its default below $HOME.
    const auto folder = [&](const char *variable, const char *belowHome) {
        if (const char *value = environment(variable); value && *value)
        {
            const auto path = storage::utf8Path(value);
            if (!path.is_absolute())
                throw std::runtime_error(std::string(variable) + " is not an absolute path: " + value);
            return path;
        }
        const char *home = environment("HOME");
        if (!home || !*home)
            throw std::runtime_error(std::string("Neither ") + variable + " nor HOME is set");
        return storage::utf8Path(home) / belowHome;
    };
    return {folder("XDG_CONFIG_HOME", ".config"), folder("XDG_DATA_HOME", ".local/share"),
            folder("XDG_CACHE_HOME", ".cache"), folder("XDG_STATE_HOME", ".local/state")};
#elif defined(_WIN32)
    // What the player keeps (settings, saves) roams with the profile; what is made again and the logs stay local.
    const auto folder = [&](const char *variable) {
        const char *value = environment(variable);
        if (!value || !*value)
            throw std::runtime_error(std::string(variable) + " is not set");
        const auto path = storage::utf8Path(value);
        if (!path.is_absolute())
            throw std::runtime_error(std::string(variable) + " is not an absolute path: " + value);
        return path;
    };
    const auto roaming = folder("APPDATA"), local = folder("LOCALAPPDATA");
    return {roaming, roaming, local, local};
#else
#error "storm::desktop::baseFolders has no per-user folders for this platform"
#endif
}

inline fs::path logsFolder(const BaseFolders &base)
{
    return base.state / kFolderName / "logs";
}

inline fs::path deviceStateFolder(const BaseFolders &base)
{
    return base.state / kFolderName / "device";
}

namespace detail
{
inline std::string hex64(uint64_t value)
{
    std::string bytes;
    for (int shift = 56; shift >= 0; shift -= 8)
        bytes += static_cast<char>(value >> shift);
    return ToHex(bytes);
}

// Empty when the file is not there; throws fs::filesystem_error when it is and cannot be read.
inline std::string fileText(const fs::path &path)
{
    if (!fs::exists(path))
        return {};
    std::ifstream file(path, std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (!file)
        throw fs::filesystem_error("Cannot read", path, std::make_error_code(std::errc::io_error));
    return text;
}
} // namespace detail

// The exact build of a game: per file of its program folder, FNV-1a 64 of its lower-case relative name, size and
// contents, summed (path_fingerprint.hpp) so the listing order does not matter; 16 hexadecimal digits. An update or a
// script mod changes it; a copy elsewhere keeps it. It keys the caches, which belong to one build.
inline std::string buildIdentity(const fs::path &game)
{
    const auto program = storage::child(game, "program");
    if (!fs::is_directory(program))
        throw std::runtime_error(game.string() + " has no PROGRAM folder: it is not a game folder");
    uint64_t identity = 0;
    std::vector<char> buffer(1 << 20);
    for (const auto &entry : fs::recursive_directory_iterator(program))
    {
        if (!entry.is_regular_file())
            continue;
        const auto name = AsciiLower(entry.path().lexically_relative(program).generic_string());
        uint64_t hash = hash::fnvRound(hash::fnv1a(name), entry.file_size());
        std::ifstream file(entry.path(), std::ios::binary);
        while (file.read(buffer.data(), static_cast<std::streamsize>(buffer.size())) || file.gcount() > 0)
            hash = hash::fnv1a(buffer.data(), static_cast<size_t>(file.gcount()), hash);
        if (!file.eof())
            throw std::runtime_error("Cannot read " + entry.path().string());
        identity += fingerprint::mix(hash);
    }
    return detail::hex64(identity);
}

// The title and the version the game's scripts show (game_texts::kTitleHeaders), in the file's own bytes; empty when
// they name none.
struct GameTitle
{
    std::string title;
    std::string version;
};

inline GameTitle gameTitle(const fs::path &game)
{
    const auto program = storage::child(game, "program");
    for (const auto name : game_texts::kTitleHeaders)
    {
        const auto script = detail::fileText(storage::child(program, fs::path(name)));
        if (auto title = game_texts::defined(script, "VERSION_NUMBER1"); !title.empty())
            return {std::move(title), game_texts::defined(script, "VERSION_NUMBER2")};
    }
    return {};
}

// The game whatever its version: the title its scripts show. It keys the saves and the settings, which every version
// and script mod of the game shares. `title` is empty when the scripts name no title: the key is then the build
// identity, and the saves follow that exact build.
struct GameKey
{
    std::string key; // 16 hexadecimal digits
    std::string title;
};

inline GameKey gameKey(const fs::path &game)
{
    auto title = gameTitle(game).title;
    if (title.empty())
        return {buildIdentity(game), {}};
    return {detail::hex64(hash::fnv1a(title)), std::move(title)};
}

// Where what the engine derives from this exact build of a game is kept.
inline fs::path cacheFolder(const BaseFolders &base, const std::string &identity)
{
    return base.cache / kFolderName / identity;
}

// The player's folders for `game`; the layers are the engine's (installed beside it), not the game's.
inline storage::Folders gameFolders(const BaseFolders &base, const fs::path &game)
{
    if (!game.is_absolute())
        throw std::invalid_argument("The game folder must be absolute: " + game.string());
    const auto settingsFile = storage::engineSettingsFile(game);
    if (!settingsFile)
        throw std::runtime_error(game.string() + " is not a game folder: it has no engine.ini or start.ini");
    const auto key = gameKey(game).key;
    storage::Folders folders{game,
                             base.data / kFolderName / key / "saves",
                             base.config / kFolderName / key,
                             {"options", *settingsFile},
                             cacheFolder(base, buildIdentity(game)),
                             {},
                             {}};
    for (const auto *root : {&folders.saves, &folders.settings, &folders.cache})
        if (storage::inside(game, *root) || storage::inside(*root, game))
            throw std::runtime_error("The player's folder " + root->string() + " and the game folder " + game.string() +
                                     " overlap: the engine never writes into the game folder");
    return folders;
}

} // namespace storm::desktop
