// The application's list of games and its players' folders (platform/app_games.hpp) for Java: GameLibrary.
#include "platform/app_games.hpp"
#include "platform/jni_text.hpp"

#include <jni.h>

#include <atomic>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#ifdef __ANDROID__
#include <android/log.h>
#else
#include <cstdio>
#endif

namespace
{
namespace library = storm::library;
using storm::jni_text::ToUtf8;

void warn(const std::string &line)
{
#ifdef __ANDROID__
    __android_log_write(ANDROID_LOG_WARN, "StormLibrary", line.c_str());
#else
    std::fprintf(stderr, "StormLibrary: %s\n", line.c_str());
#endif
}

library::AppGames appGames(JNIEnv *env, jstring user, jstring root)
{
    return {storm::storage::utf8Path(ToUtf8(env, user)),
            root ? storm::storage::utf8Path(ToUtf8(env, root)) : library::fs::path()};
}

jstring javaText(JNIEnv *env, const std::string &text)
{
    return storm::jni_text::ToJavaReporting(env, text, "StormLibrary", "library");
}

// Strings for GameLibrary, a missing one as null; null when Java threw meanwhile.
jobjectArray javaTexts(JNIEnv *env, const std::vector<std::optional<std::string>> &texts)
{
    const auto type = env->FindClass("java/lang/String");
    const auto array = type ? env->NewObjectArray(static_cast<jsize>(texts.size()), type, nullptr) : nullptr;
    jsize at = 0;
    for (const auto &text : texts)
    {
        if (array && text)
            if (const auto value = javaText(env, *text))
            {
                env->SetObjectArrayElement(array, at, value);
                env->DeleteLocalRef(value);
            }
        if (env->ExceptionCheck())
            return nullptr;
        ++at;
    }
    return array;
}

// {games: the rows of the launcher screen's `games`, saved: false when the list on disk is not this one}.
std::string shown(const library::AppGames &games, const library::Refreshed &now)
{
    const auto &list = now.library;
    auto all = nlohmann::json::array();
    for (const auto &game : list.games)
    {
        std::string problem;
        try
        {
            library::describe(games.root / game.folder);
        }
        catch (const library::NotPlayable &error)
        {
            problem = library::refusalName(games.root.empty() ? library::Refusal::Unreadable : error.refusal);
        }
        nlohmann::json row{{"id", library::utf8Text(game.folder)},
                           {"name", game.title},
                           {"version", game.version},
                           {"build", game.build},
                           {"problem", problem},
                           {"selected", game.folder == list.last}};
        if (game.bytes)
            row["bytes"] = *game.bytes;
        all.push_back(std::move(row));
    }
    for (const auto &[folder, refusal] : now.unreadable)
        all.push_back({{"id", library::utf8Text(folder)},
                       {"name", ""},
                       {"version", ""},
                       {"build", ""},
                       {"problem", library::refusalName(refusal)},
                       {"selected", false}});
    return nlohmann::json{{"games", std::move(all)}, {"saved", now.unsaved.empty()}}.dump();
}

std::string shown(const library::AppGames &games, library::Library list)
{
    return shown(games, library::Refreshed{std::move(list), {}, {}});
}

// Runs `call`; what it throws is an IOException in Java.
template <class Call> auto guarded(JNIEnv *env, Call &&call) -> decltype(call())
{
    try
    {
        return call();
    }
    catch (const std::exception &error)
    {
        storm::jni_text::Throw(env, "java/io/IOException", error.what());
        return {};
    }
}
} // namespace

extern "C" JNIEXPORT jboolean JNICALL Java_org_stormengine_port_GameLibrary_isTitleHeader(JNIEnv *env, jclass,
                                                                                          jstring name)
{
    return guarded(env, [&]() -> jboolean { return storm::game_texts::isTitleHeader(ToUtf8(env, name)); });
}

extern "C" JNIEXPORT jboolean JNICALL Java_org_stormengine_port_GameLibrary_isGame(JNIEnv *env, jclass, jstring name)
{
    return guarded(env, [&]() -> jboolean { return library::isAppGame(ToUtf8(env, name)); });
}

extern "C" JNIEXPORT jstring JNICALL Java_org_stormengine_port_GameLibrary_refresh(JNIEnv *env, jclass, jstring user,
                                                                                   jstring root, jstring added)
{
    return guarded(env, [&] {
        const auto games = appGames(env, user, root);
        return javaText(env, shown(games, library::refresh(games, warn, added ? ToUtf8(env, added) : std::string())));
    });
}

extern "C" JNIEXPORT jstring JNICALL Java_org_stormengine_port_GameLibrary_select(JNIEnv *env, jclass, jstring user,
                                                                                  jstring root, jstring game)
{
    return guarded(env, [&] {
        const auto games = appGames(env, user, root);
        return javaText(env, shown(games, library::select(games, ToUtf8(env, game))));
    });
}

extern "C" JNIEXPORT jstring JNICALL Java_org_stormengine_port_GameLibrary_prepare(JNIEnv *env, jclass, jstring user,
                                                                                   jstring root, jstring game)
{
    return guarded(env, [&] {
        const auto games = appGames(env, user, root);
        return javaText(env, shown(games, library::prepare(games, ToUtf8(env, game), warn)));
    });
}

extern "C" JNIEXPORT jstring JNICALL Java_org_stormengine_port_GameLibrary_measure(JNIEnv *env, jclass, jstring user,
                                                                                   jstring root, jstring game)
{
    return guarded(env, [&] {
        const auto games = appGames(env, user, root);
        const auto name = ToUtf8(env, game);
        const auto bytes = library::folderBytes(games.root / storm::storage::utf8Path(name), std::atomic<bool>(false));
        return javaText(env, shown(games, library::measured(games, name, *bytes)));
    });
}

extern "C" JNIEXPORT jstring JNICALL Java_org_stormengine_port_GameLibrary_forget(JNIEnv *env, jclass, jstring user,
                                                                                  jstring root, jstring game)
{
    return guarded(env,
                   [&] { return javaText(env, library::forget(appGames(env, user, root), ToUtf8(env, game)).build); });
}

extern "C" JNIEXPORT jobjectArray JNICALL Java_org_stormengine_port_GameLibrary_admission(JNIEnv *env, jclass,
                                                                                          jstring user, jstring root,
                                                                                          jstring copy)
{
    return guarded(env, [&] {
        const auto found = library::admission(appGames(env, user, root), storm::storage::utf8Path(ToUtf8(env, copy)));
        const auto text = [](const std::string &name) { return name.empty() ? std::nullopt : std::optional(name); };
        return javaTexts(env, {text(found.name), text(found.same)});
    });
}

// The game's folder, the player's, the build, the title; then for each of the other saves its folder, until when
// (null: all) and the title of their game.
extern "C" JNIEXPORT jobjectArray JNICALL Java_org_stormengine_port_GameLibrary_selected(JNIEnv *env, jclass,
                                                                                         jstring user, jstring root)
{
    return guarded(env, [&]() -> jobjectArray {
        const auto found = library::selected(appGames(env, user, root));
        if (!found)
            return nullptr;
        std::vector<std::optional<std::string>> texts{library::utf8Text(found->game), library::utf8Text(found->player),
                                                      found->build, found->title};
        for (const auto &other : found->others)
        {
            texts.emplace_back(library::utf8Text(other.saves));
            texts.push_back(other.until ? std::optional(std::to_string(*other.until)) : std::nullopt);
            texts.emplace_back(other.title);
        }
        return javaTexts(env, texts);
    });
}
