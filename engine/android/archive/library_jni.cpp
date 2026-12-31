// The application's list of games and its players' folders (platform/app_games.hpp) for Java: GameLibrary.
#include "platform/app_games.hpp"
#include "platform/jni_text.hpp"

#include <jni.h>

#include <atomic>
#include <initializer_list>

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
jobjectArray javaTexts(JNIEnv *env, std::initializer_list<const std::string *> texts)
{
    const auto type = env->FindClass("java/lang/String");
    const auto array = type ? env->NewObjectArray(static_cast<jsize>(texts.size()), type, nullptr) : nullptr;
    jsize at = 0;
    for (const auto *text : texts)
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

// The rows of the launcher screen's `games` (engine launcher.cpp).
std::string rows(const library::AppGames &games, const library::Library &list)
{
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
    return all.dump();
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

extern "C" JNIEXPORT jboolean JNICALL Java_org_stormengine_port_GameLibrary_titleHeader(JNIEnv *env, jclass,
                                                                                        jstring name)
{
    return storm::game_texts::isTitleHeader(ToUtf8(env, name));
}

extern "C" JNIEXPORT jstring JNICALL Java_org_stormengine_port_GameLibrary_refresh(JNIEnv *env, jclass, jstring user,
                                                                                   jstring root, jstring added)
{
    return guarded(env, [&] {
        const auto games = appGames(env, user, root);
        return javaText(env, rows(games, library::refresh(games, warn, added ? ToUtf8(env, added) : std::string())));
    });
}

extern "C" JNIEXPORT jstring JNICALL Java_org_stormengine_port_GameLibrary_select(JNIEnv *env, jclass, jstring user,
                                                                                  jstring root, jstring game)
{
    return guarded(env, [&] {
        const auto games = appGames(env, user, root);
        return javaText(env, rows(games, library::select(games, ToUtf8(env, game))));
    });
}

extern "C" JNIEXPORT jstring JNICALL Java_org_stormengine_port_GameLibrary_prepare(JNIEnv *env, jclass, jstring user,
                                                                                   jstring root, jstring game)
{
    return guarded(env, [&] {
        const auto games = appGames(env, user, root);
        return javaText(env, rows(games, library::prepare(games, ToUtf8(env, game), warn)));
    });
}

extern "C" JNIEXPORT jstring JNICALL Java_org_stormengine_port_GameLibrary_measure(JNIEnv *env, jclass, jstring user,
                                                                                   jstring root, jstring game)
{
    return guarded(env, [&] {
        const auto games = appGames(env, user, root);
        const auto name = ToUtf8(env, game);
        const auto bytes = library::folderBytes(games.root / storm::storage::utf8Path(name), std::atomic<bool>(false));
        return javaText(env, rows(games, library::measured(games, name, *bytes)));
    });
}

extern "C" JNIEXPORT jstring JNICALL Java_org_stormengine_port_GameLibrary_forget(JNIEnv *env, jclass, jstring user,
                                                                                  jstring root, jstring game)
{
    return guarded(env, [&] {
        return javaText(env, library::forget(appGames(env, user, root), ToUtf8(env, game)).build);
    });
}

extern "C" JNIEXPORT jobjectArray JNICALL Java_org_stormengine_port_GameLibrary_admission(JNIEnv *env, jclass,
                                                                                          jstring user, jstring root,
                                                                                          jstring copy)
{
    return guarded(env, [&] {
        const auto found = library::admission(appGames(env, user, root), storm::storage::utf8Path(ToUtf8(env, copy)));
        return javaTexts(env, {found.name.empty() ? nullptr : &found.name, found.same.empty() ? nullptr : &found.same});
    });
}

extern "C" JNIEXPORT jobjectArray JNICALL Java_org_stormengine_port_GameLibrary_selected(JNIEnv *env, jclass,
                                                                                         jstring user, jstring root)
{
    return guarded(env, [&]() -> jobjectArray {
        const auto found = library::selected(appGames(env, user, root));
        if (!found)
            return nullptr;
        const auto game = library::utf8Text(found->game), player = library::utf8Text(found->player);
        const auto former = found->former ? library::utf8Text(found->former->first) : std::string();
        const auto before = found->former ? std::to_string(found->former->second) : std::string();
        const auto optional = [&](const std::string &text) { return found->former ? &text : nullptr; };
        return javaTexts(env, {&game, &player, &found->build, &found->title, optional(former), optional(before)});
    });
}
