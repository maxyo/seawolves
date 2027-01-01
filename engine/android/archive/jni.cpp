#include "storm_archive.h"
#include "internal.hpp"
#include "safe_names.hpp"
#include "platform/apk_assets.hpp"
#include <android/asset_manager_jni.h>
#include <optional>
#include "app_upcalls.hpp"
#include "platform/jni_text.hpp"
#include "save_trash.hpp"
#include "platform/storage.hpp"
#include <jni.h>
#include <algorithm>
#include <string>
#include <memory>
#include <stdexcept>
namespace
{
using storm::jni_text::ToUtf8;
// The reader's text quotes names inside the player's archive, which need not be UTF-8 (a ZIP without the UTF-8 flag).
jstring java_string(JNIEnv *env, const char *data)
{
    return storm::jni_text::ToJavaReporting(env, data, "StormArchive", "archive");
}
// A path or password from Java (null: none).
struct Text
{
    std::string value;
    Text(JNIEnv *env, jstring s)
    {
        if (s)
            value = ToUtf8(env, s);
    }
    const char *data() const
    {
        return value.c_str();
    }
};
// The call's NativeArchives.Result: its status, the reader's message and its document (null: none).
jobject result(JNIEnv *e, int code, const char *error, const char *json = nullptr)
{
    constexpr auto of = storm::android::upcall::NativeArchives_Result::of;
    std::string name = storm::android::upcall::NativeArchives_Result::className;
    std::replace(name.begin(), name.end(), '.', '/');
    auto cls = e->FindClass(name.c_str());
    if (!cls)
        return nullptr;
    auto make = e->GetStaticMethodID(cls, of.name, of.signature);
    auto message = make ? java_string(e, error) : nullptr;
    auto document = message && json && *json ? java_string(e, json) : nullptr;
    jobject out = nullptr;
    if (message && (document || !json || !*json))
        out = e->CallStaticObjectMethod(cls, make, static_cast<jint>(code), message, document);
    for (const jobject local :
         {static_cast<jobject>(cls), static_cast<jobject>(message), static_cast<jobject>(document)})
        if (local)
            e->DeleteLocalRef(local);
    return out;
}
struct Callback
{
    JNIEnv *env;
    jobject target;
    jmethodID method;
};
int progress(void *data, int stage, const char *path, uint64_t bytes, uint64_t total, uint64_t files)
{
    auto &c = *static_cast<Callback *>(data);
    if (!c.target)
        return 0;
    if (c.env->ExceptionCheck())
        return 1;
    auto text = java_string(c.env, path);
    if (!text)
        return 1;
    bool cancel =
        c.env->CallBooleanMethod(c.target, c.method, static_cast<jint>(stage), text, static_cast<jlong>(bytes),
                                 static_cast<jlong>(total), static_cast<jlong>(files));
    bool exception = c.env->ExceptionCheck();
    c.env->DeleteLocalRef(text);
    return cancel || exception;
}
// [totalBytes,fileBytes,entries,seconds,scratchBytes,depth,ratio,reserveBytes,memoryBytes]
bool source_limits(JNIEnv *env, jlongArray bounds, storm_archive_source_limits &limits)
{
    if (env->GetArrayLength(bounds) != 9)
        return false;
    jlong v[9];
    env->GetLongArrayRegion(bounds, 0, 9, v);
    if (env->ExceptionCheck())
        return false;
    for (auto x : v)
        if (x <= 0)
            return false;
    limits = {uint64_t(v[0]), uint64_t(v[1]), uint64_t(v[2]), uint64_t(v[3]), uint64_t(v[4]),
              uint64_t(v[5]), uint64_t(v[6]), uint64_t(v[7]), uint64_t(v[8])};
    return true;
}
bool callback(JNIEnv *env, jobject cb, Callback &out)
{
    constexpr auto progress = storm::android::upcall::NativeArchives_Progress::onProgress;
    out = {env, cb, nullptr};
    if (!cb)
        return true;
    auto cls = env->GetObjectClass(cb);
    if (!cls)
        return false;
    out.method = env->GetMethodID(cls, progress.name, progress.signature);
    env->DeleteLocalRef(cls);
    return out.method != nullptr;
}
template <class F> jobject boundary(JNIEnv *env, F f)
{
    try
    {
        return f();
    }
    catch (const std::bad_alloc &)
    {
        storm::jni_text::Throw(env, "java/lang/OutOfMemoryError", "Native archive metadata memory limit exceeded");
    }
    catch (const std::exception &x)
    {
        storm::jni_text::Throw(env, "java/lang/IllegalArgumentException", x.what());
    }
    catch (...)
    {
        storm::jni_text::Throw(env, "java/lang/IllegalStateException", "Native archive failure");
    }
    return nullptr;
}
// The script patch layer the APK carries, read through the app's AssetManager `assets`; none for null.
std::optional<storm_archive_layer> apk_layer(JNIEnv *env, jobject assets)
{
    if (!assets)
        return std::nullopt;
    return storm_archive_layer{storm::apk::layer(AAssetManager_fromJava(env, assets), "script-patches")};
}
} // namespace
// Results are NativeArchives.Result; the document is the discovery document or a failure description (encrypted,
// no space, missing volumes), or null.
extern "C" JNIEXPORT jobject JNICALL Java_org_stormengine_port_NativeArchives_discover(JNIEnv *env, jclass,
                                                                                       jstring source, jstring scratch,
                                                                                       jstring password, jobject assets,
                                                                                       jlongArray bounds, jobject cb)
{
    return boundary(env, [&]() -> jobject {
        Text src(env, source), tmp(env, scratch), secret(env, password);
        storm_archive_source_limits limits{};
        if (!bounds || !source_limits(env, bounds, limits))
            return env->ExceptionCheck() ? nullptr
                                         : result(env, STORM_ARCHIVE_LIMIT, "Expected nine positive source limits", "");
        Callback progress_callback;
        if (!callback(env, cb, progress_callback))
            return nullptr;
        const auto layer = apk_layer(env, assets);
        char error[2048]{};
        char *raw = nullptr;
        int code = storm_archive_discover(src.data(), tmp.data(), password ? secret.data() : nullptr,
                                          layer ? &*layer : nullptr, &limits, progress, &progress_callback, &raw, error,
                                          sizeof(error));
        std::unique_ptr<char, decltype(&storm_archive_free)> json(raw, storm_archive_free);
        if (env->ExceptionCheck())
            return nullptr;
        return result(env, code, error, json ? json.get() : "");
    });
}
extern "C" JNIEXPORT jobject JNICALL Java_org_stormengine_port_NativeArchives_extractRoot(
    JNIEnv *env, jclass, jstring source, jstring scratch, jstring password, jstring id, jstring staging,
    jlongArray bounds, jobject cb)
{
    return boundary(env, [&]() -> jobject {
        Text src(env, source), tmp(env, scratch), root(env, id), out(env, staging), secret(env, password);
        storm_archive_source_limits limits{};
        if (!bounds || !source_limits(env, bounds, limits))
            return env->ExceptionCheck() ? nullptr
                                         : result(env, STORM_ARCHIVE_LIMIT, "Expected nine positive source limits", "");
        Callback progress_callback;
        if (!callback(env, cb, progress_callback))
            return nullptr;
        char error[2048]{};
        char *raw = nullptr;
        int code =
            storm_archive_extract_root(src.data(), tmp.data(), password ? secret.data() : nullptr, root.data(),
                                       out.data(), &limits, progress, &progress_callback, &raw, error, sizeof(error));
        std::unique_ptr<char, decltype(&storm_archive_free)> json(raw, storm_archive_free);
        if (env->ExceptionCheck())
            return nullptr;
        return result(env, code, error, json ? json.get() : "");
    });
}
// The sets of the APK's script patch layer (storm_archive_patch_layer).
extern "C" JNIEXPORT jobject JNICALL Java_org_stormengine_port_NativeArchives_patchLayer(JNIEnv *env, jclass,
                                                                                         jobject assets)
{
    return boundary(env, [&]() -> jobject {
        const auto layer = apk_layer(env, assets);
        char error[2048]{};
        char *raw = nullptr;
        int code = storm_archive_patch_layer(layer ? &*layer : nullptr, &raw, error, sizeof(error));
        std::unique_ptr<char, decltype(&storm_archive_free)> json(raw, storm_archive_free);
        return result(env, code, error, json ? json.get() : "");
    });
}
// Removes a tree by the bytes of its names (storm_archive_remove_tree).
extern "C" JNIEXPORT jobject JNICALL Java_org_stormengine_port_NativeArchives_removeTree(JNIEnv *env, jclass,
                                                                                         jstring path)
{
    return boundary(env, [&]() -> jobject {
        Text target(env, path);
        char error[2048]{};
        int code = storm_archive_remove_tree(path ? target.data() : nullptr, error, sizeof(error));
        return result(env, code, error);
    });
}
namespace
{
// A name's check by the reader's rule; text that no file name holds (U+0000, a lone surrogate) is refused with its
// reason.
template <typename Rule> jstring unsafe_text(JNIEnv *env, jstring text, Rule rule)
{
    std::string why;
    try
    {
        const char *reason = text ? rule(ToUtf8(env, text)) : "no name";
        if (!reason)
            return nullptr;
        why = reason;
    }
    catch (const std::invalid_argument &error)
    {
        why = error.what();
    }
    return java_string(env, why.c_str());
}
} // namespace
// null when `relativePath` (components separated by '/') is safe by the reader's one rule (safe_names.hpp), else why
// not.
extern "C" JNIEXPORT jstring JNICALL Java_org_stormengine_port_NativeArchives_unsafePath(JNIEnv *env, jclass,
                                                                                         jstring relativePath)
{
    return unsafe_text(env, relativePath,
                       [](const std::string &path) { return storm_archive::unsafe_relative_path(path); });
}
// null when `name` is one safe component by the same rule, else why not.
extern "C" JNIEXPORT jstring JNICALL Java_org_stormengine_port_NativeArchives_unsafeName(JNIEnv *env, jclass,
                                                                                         jstring name)
{
    return unsafe_text(env, name, [](const std::string &text) { return storm_archive::unsafe_component(text); });
}
// The engine's rules for the names in a save folder (save_trash.hpp), as the app's save export and restore ask them.
extern "C" JNIEXPORT jboolean JNICALL Java_org_stormengine_port_NativeArchives_carriedSaveName(JNIEnv *env, jclass,
                                                                                               jstring name)
{
    try
    {
        return name && storm::save::isCarriedName(ToUtf8(env, name)) ? JNI_TRUE : JNI_FALSE;
    }
    catch (const std::invalid_argument &) // text no file name holds (U+0000, a lone surrogate)
    {
        return JNI_FALSE;
    }
}
extern "C" JNIEXPORT jboolean JNICALL Java_org_stormengine_port_NativeArchives_reservedSaveName(JNIEnv *env, jclass,
                                                                                                jstring name)
{
    try
    {
        return name && storm::save::isReservedName(ToUtf8(env, name)) ? JNI_TRUE : JNI_FALSE;
    }
    catch (const std::invalid_argument &)
    {
        return JNI_FALSE;
    }
}
// `name` as the engine compares save path components.
extern "C" JNIEXPORT jstring JNICALL Java_org_stormengine_port_NativeArchives_foldedSaveName(JNIEnv *env, jclass,
                                                                                             jstring name)
{
    try
    {
        return name ? java_string(env, storm::storage::folded(ToUtf8(env, name)).c_str()) : nullptr;
    }
    catch (const std::invalid_argument &x)
    {
        storm::jni_text::Throw(env, "java/lang/IllegalArgumentException", x.what());
        return nullptr;
    }
}
// null when the file at `path` is a whole save container (the engine's own reader: header, state and description
// unpack), else why not (the field at fault). Whether the game loads its state is decided at the load. Reads only.
extern "C" JNIEXPORT jstring JNICALL Java_org_stormengine_port_NativeArchives_checkSave(JNIEnv *env, jclass,
                                                                                        jstring path)
{
    try
    {
        std::string error;
        if (storm::save::checkFile(Text(env, path).value, error))
            return nullptr;
        return java_string(env, error.c_str());
    }
    catch (const std::bad_alloc &)
    {
        storm::jni_text::Throw(env, "java/lang/OutOfMemoryError", "Native save check memory limit exceeded");
    }
    catch (const std::exception &x)
    {
        storm::jni_text::Throw(env, "java/lang/IllegalArgumentException", x.what());
    }
    return nullptr;
}
