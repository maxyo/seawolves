#pragma once

// The desktop's per-user folders, whatever the game; a game's own below them: desktop_settings.hpp. engine/README.md,
// "Where files live".

#include "storage.hpp"

#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>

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

// Where what the engine derives from this exact build of a game is kept.
inline fs::path cacheFolder(const BaseFolders &base, const std::string &identity)
{
    return base.cache / kFolderName / identity;
}
} // namespace storm::desktop
