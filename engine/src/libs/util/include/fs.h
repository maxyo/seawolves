#pragma once

#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include "platform/storage.hpp"
#ifdef __ANDROID__
#include "platform/android_runtime.hpp"
#else
#include "platform/desktop_folders.hpp"
#endif

/* Filesystem proxy */
namespace fs
{
using namespace std::filesystem;

// Everything derived and rebuildable (texture, program and script caches, baked maps, relief maps): Android's app
// cache (storm::android::cacheDirectory), which the system may empty at any time; the game's cache folder on desktop.
// Saves, options and logs never go here.
inline path GetCachePath()
{
#if defined(__ANDROID__)
    static const path path = storm::android::cacheDirectory();
    return path;
#else
    const auto &cache = storm::storage::folders().cache;
    if (cache.empty())
        throw std::logic_error("This program keeps no cache");
    return cache;
#endif
}

// Known before the game folder, so that a failure to find the game is logged.
inline path GetLogsPath()
{
#if defined(__ANDROID__)
    static const path path = storm::android::userDirectory() / "Logs";
#else
    static const path path = storm::desktop::logsFolder(
        storm::desktop::baseFolders([](const char *name) -> const char * { return std::getenv(name); }));
#endif
    return path;
}

// Facts about this device that must outlive a cache clear (the GPU crash guards' records): the app's private files on
// Android, the per-user state folder on desktop.
inline path GetDeviceStatePath()
{
#if defined(__ANDROID__)
    static const path path = storm::android::userDirectory() / "DeviceState";
#else
    static const path path = storm::desktop::deviceStateFolder(
        storm::desktop::baseFolders([](const char *name) -> const char * { return std::getenv(name); }));
#endif
    return path;
}

inline path GetSaveDataPath()
{
    return storm::storage::folders().saves;
}

// The running game's engine settings file (storm::storage::engineSettingsFile).
inline std::string EngineSettingsFileName()
{
    const auto name = storm::storage::engineSettingsFile(storm::storage::folders().game);
    // Without one the first name: each reader says what it does about a file that is not there.
    return name ? *name : std::string(storm::storage::kEngineSettingsFiles[0]);
}
} // namespace fs
