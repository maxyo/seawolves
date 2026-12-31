#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <SDL2/SDL.h>
#ifdef __ANDROID__
#include <SDL2/SDL_system.h>
#include <android/log.h>
#include <jni.h>
#include <optional>
#include "app_upcalls.hpp"
#include "jni_text.hpp"
#include "apk_assets.hpp"
#include "storage.hpp"
#include <android/asset_manager_jni.h>
#include <memory>
#endif

namespace storm::android
{
// How often the app went to the background (Lifecycle::consume), for code that must notice it without seeing the
// event queue (the automatic graphics preset's measurement, renderer auto_preset.hpp). Game thread.
inline std::atomic<uint32_t> backgroundEntries{0};

// Only mutate on the game thread while consuming SDL's event queue.
class Lifecycle
{
  public:
    void consume(unsigned type)
    {
        switch (type)
        {
        case SDL_APP_WILLENTERBACKGROUND:
        case SDL_APP_DIDENTERBACKGROUND:
            if (!background_)
                backgroundEntries.fetch_add(1);
            background_ = true;
            break;
        case SDL_APP_DIDENTERFOREGROUND:
            background_ = false;
            break;
        case SDL_APP_TERMINATING:
        case SDL_QUIT:
            terminating_ = true;
            break;
        default:
            break;
        }
    }
    bool canRun() const
    {
        return !background_ && !terminating_;
    }
    bool terminating() const
    {
        return terminating_;
    }

  private:
    bool background_ = false;
    bool terminating_ = false;
};

// The engine's private data that no game owns (the logs, the device's state): known before any game folder is, so the
// logs open before the game folder is checked and its failure is logged.
inline std::filesystem::path userDirectory(const char *internal)
{
    if (!internal || !*internal)
        throw std::runtime_error("Android internal storage is unavailable");
    const std::filesystem::path privateRoot(internal);
    if (!privateRoot.is_absolute())
        throw std::runtime_error("Android storage roots must be absolute");
    return privateRoot / "storm";
}

// `path` as the activity names it, `what` it is: an absolute folder.
inline std::filesystem::path activityFolder(const std::string &path, const char *what)
{
    auto folder = std::filesystem::u8path(path);
    if (!folder.is_absolute())
        throw std::runtime_error(std::string(what) + " is not an absolute path: " + path);
    return folder;
}

#ifdef __ANDROID__
inline std::filesystem::path userDirectory()
{
    return userDirectory(SDL_AndroidGetInternalStoragePath());
}

// An upcall to the game activity's method `java` (upcall::GameActivity): `call(env, activity, method)` makes it and
// returns whether it had what it needed. The activity ships with this engine, so a missing method is logged as an
// error; a Java exception is described to logcat and cleared. True when the call ran, succeeded and Java threw
// nothing; false without a game activity.
template <class Call> bool CallActivity(const JavaMethod &java, Call &&call)
{
    auto *env = static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv());
    const auto activity = env ? static_cast<jobject>(SDL_AndroidGetActivity()) : nullptr;
    if (!activity)
        return false;
    const auto type = env->GetObjectClass(activity);
    const auto method = type ? env->GetMethodID(type, java.name, java.signature) : nullptr;
    if (type)
        env->DeleteLocalRef(type);
    bool done = false;
    if (method)
        done = call(env, activity, method) && !env->ExceptionCheck();
    else
    {
        env->ExceptionClear();
        __android_log_print(ANDROID_LOG_ERROR, "StormEngine", "GameActivity.%s%s is missing", java.name,
                            java.signature);
    }
    if (env->ExceptionCheck())
    {
        env->ExceptionDescribe();
        env->ExceptionClear();
    }
    env->DeleteLocalRef(activity);
    return done;
}

// The text a String getter of the activity returns, as CallActivity's call: `take` throws `unavailable` when there is
// none, `unreadable` and why when it is not valid text.
struct ActivityText
{
    std::optional<std::string> text;
    std::string error;
    bool operator()(JNIEnv *env, jobject activity, jmethodID method)
    {
        const auto value = static_cast<jstring>(env->CallObjectMethod(activity, method));
        if (env->ExceptionCheck() || !value)
        {
            if (value)
                env->DeleteLocalRef(value);
            return false;
        }
        text = jni_text::TryToUtf8(env, value, error);
        env->DeleteLocalRef(value);
        return true;
    }
    std::string take(bool called, const char *unavailable, const char *unreadable)
    {
        if (!error.empty())
            throw std::runtime_error(unreadable + error);
        if (!called || !text)
            throw std::runtime_error(unavailable);
        return *text;
    }
};

// What a String getter of the activity names, an absolute folder. Throws.
inline std::filesystem::path activityFolder(const JavaMethod &getter, const char *what)
{
    ActivityText read;
    const bool called = CallActivity(getter, read);
    return activityFolder(read.take(called, (std::string(what) + " is unavailable").c_str(),
                                    (std::string(what) + " cannot be read: ").c_str()),
                          what);
}

// The cache of the game's build (GameActivity.getCacheRoot: (getExternalCacheDir() ?: getCacheDir())/engine/<build>):
// everything the engine derives and can make again. «Очистить кэш» and low storage delete it at any time, even while
// the game runs, so each subsystem below it rebuilds what is missing and logs it. Use fs::GetCachePath().
inline std::filesystem::path cacheDirectory()
{
    return activityFolder(upcall::GameActivity::getCacheRoot, "Android cache root (GameActivity.getCacheRoot)");
}

inline std::filesystem::path gameDirectory()
{
    return activityFolder(upcall::GameActivity::getGameDataDirectory,
                          "The selected game's folder (GameActivity.getGameDataDirectory)");
}

// The activity's AssetManager, held by a global reference for the process: the layers and the UI pack read the APK
// through it while the game runs.
inline AAssetManager *assets()
{
    static AAssetManager *const manager = [] {
        jobject held = nullptr;
        CallActivity(JavaMethod{"getAssets", "()Landroid/content/res/AssetManager;"},
                     [&](JNIEnv *env, jobject activity, jmethodID method) {
                         const auto local = env->CallObjectMethod(activity, method);
                         if (env->ExceptionCheck() || !local)
                             return false;
                         held = env->NewGlobalRef(local);
                         env->DeleteLocalRef(local);
                         return true;
                     });
        if (!held)
            throw std::runtime_error("The APK's assets (Activity.getAssets) are unavailable");
        return AAssetManager_fromJava(static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv()), held);
    }();
    return manager;
}

// The selected game, the player's own folder of it and its cache, with the layers read from the APK's assets.
inline storage::Folders folders()
{
    const auto player =
        activityFolder(upcall::GameActivity::getUserDirectory, "The player's folder (GameActivity.getUserDirectory)");
    return {gameDirectory(),
            player / "SaveData",
            player,
            {"options"},
            cacheDirectory(),
            {apk::layer(assets(), "mobile-ui"), apk::layer(assets(), "engine-shaders"),
             apk::layer(assets(), "script-patches")},
            {}};
}

inline void prepareGameDirectory()
{
    const auto game = gameDirectory();
    if (!storage::engineSettingsFile(game))
        throw std::runtime_error("Place your legally obtained game files, including engine.ini, in " + game.string());
    std::filesystem::current_path(game);
}
#endif
} // namespace storm::android
