#pragma once

// What tells one game, and one build of it, from another: read out of its folder.

#include "../fnv_hash.hpp"
#include "../hex.hpp"
#include "../istring.hpp"
#include "game_texts.hpp"
#include "path_fingerprint.hpp"
#include "storage.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace storm::library
{
namespace fs = std::filesystem;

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

namespace detail
{
// A version as a word: "1.3.2", "v1.3", "v.1.3.2", "ver.2.0".
inline bool isVersion(std::string_view word)
{
    const auto number = word.find_first_of("0123456789");
    const auto before = AsciiLower(std::string(word.substr(0, number)));
    return number != word.npos && word.find_first_not_of("0123456789.", number) == word.npos &&
           word.find('.', number) < word.size() - 1 &&
           (before.empty() || before == "v" || before == "v." || before == "ver" || before == "ver.");
}

// Some mods write their version into the title itself.
inline std::string withoutVersion(std::string_view title)
{
    std::string kept;
    while (!title.empty())
    {
        const auto word = title.substr(0, title.find(' '));
        title.remove_prefix(std::min(word.size() + 1, title.size()));
        if (word.empty() || isVersion(word))
            continue;
        kept += (kept.empty() ? "" : " ") + std::string(word);
    }
    return kept;
}
} // namespace detail

// The game whatever its version: the title its scripts show, less a version in it. It keys the saves and the settings,
// which every version and script mod of the game shares. `title` is empty when the scripts name no title: the key is
// then the build identity, and the saves follow that exact build.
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
    const auto versionless = detail::withoutVersion(title);
    return {detail::hex64(hash::fnv1a(versionless.empty() ? title : versionless)), std::move(title)};
}

// A key or a build as detail::hex64 writes it.
inline bool isIdentity(std::string_view text)
{
    return text.size() == 16 && text.find_first_not_of("0123456789abcdef") == text.npos;
}
} // namespace storm::library
