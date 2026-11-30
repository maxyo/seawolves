#pragma once

// Case-insensitive resource path index for case-sensitive filesystems.
//
// The game refers to files with arbitrary case and either relative to the
// working directory ("resource\\ini\\x.ini") or through the absolute game
// directory. The index maps both lowercase spellings to the real on-disk path.
//
// The working directory is the game directory (FILE_SERVICE::_GetExecutableDirectory),
// so one walk of it derives both key families from each entry.

#include "../istring.hpp"

#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>

namespace storm::resource_index
{
using Map = std::unordered_map<std::string, std::string>;

// `path` as the directory iterator reports it, `prefix` already lowercase.
inline void add(Map &map, const std::string &path, const std::string &prefix)
{
    auto key = ResourceKey(path);
    const bool below = key.compare(0, prefix.size(), prefix) == 0;
    const auto under = [&](std::string_view directory) {
        return below && key.compare(prefix.size(), directory.size(), directory) == 0;
    };
    const bool ini = key.size() >= 4 && key.compare(key.size() - 4, 4, ".ini") == 0;
    if (under("program") || under("resource") || under("save") || ini)
        map[std::move(key)] = path;
}

inline bool indexable(const std::filesystem::directory_entry &entry)
{
    return entry.is_regular_file() || entry.is_directory();
}

// `root` is the game directory with a trailing separator ('/', or Windows' own '\\') and must be the working directory.
inline void scan(Map &map, const std::string &root)
{
    std::error_code error;
    const char last = root.empty() ? '\0' : root.back();
    const bool separated = last == '/' || last == static_cast<char>(std::filesystem::path::preferred_separator);
    // Canonical paths, not std::filesystem::equivalent: libstdc++ on Windows cannot open a directory to compare it.
    const auto here = std::filesystem::canonical(std::filesystem::current_path(), error);
    if (!separated || error || here != std::filesystem::canonical(root, error) || error)
        throw std::runtime_error("The resource index root '" + root + "' is not the working directory");
    const auto prefix = ResourceKey(root);
    for (const auto &entry : std::filesystem::recursive_directory_iterator(root))
    {
        if (!indexable(entry))
            continue;
        const auto absolute = entry.path().string();
        add(map, absolute.substr(root.size()), "");
        add(map, absolute, prefix);
    }
}
} // namespace storm::resource_index
