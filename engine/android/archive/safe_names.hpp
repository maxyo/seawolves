#pragma once
// The one rule for a name that comes from untrusted input: an archive's entries (archive.cpp path_parts), a torrent's
// paths (android/torrent), the documents and folders the player picks (the app, through NativeArchives.unsafePath).
// A name is UTF-8 and every component is written as a file or folder name on any of the systems a game copy comes
// from: no traversal, no separators or drive/ADS colons, no control character (C0, DEL, C1), no trailing dot or space
// (Windows drops them, so two names could become one).
#include "platform/jni_text.hpp"

#include <string_view>

namespace storm_archive
{
// Bytes of one component (ext4's NAME_MAX) and of a whole relative path.
inline constexpr size_t kMaxComponentBytes = 255, kMaxPathBytes = 1024;
// Components of one relative path: the deepest real game file is 10 below its root (TEHO 1.7.3 and Caribbean Legend
// 2.0, counted on their installed copies), inside up to a few wrapper folders of an archive.
inline constexpr size_t kMaxComponents = 32;

// The part of the rule that holds for a name in any encoding: a torrent's legacy spelling beside its UTF-8 one is
// checked by it alone (only the UTF-8 spelling is ever written).
inline const char *unsafe_component_bytes(std::string_view name)
{
    if (name.empty() || name == "." || name == "..")
        return "an empty, '.' or '..' name";
    if (name.size() > kMaxComponentBytes)
        return "a name longer than 255 bytes";
    if (name.back() == '.' || name.back() == ' ')
        return "a name ending in a dot or a space";
    for (const unsigned char c : name)
        if (c < 32 || c == 127 || c == '/' || c == '\\' || c == ':')
            return "a control character, a separator or a colon";
    return nullptr;
}

// Why `name` is not a safe single component, or nullptr.
inline const char *unsafe_component(std::string_view name)
{
    if (const char *why = unsafe_component_bytes(name))
        return why;
    for (size_t at = 0; at < name.size();)
    {
        const auto [c, length] = storm::jni_text::DecodeUtf8(name, at);
        if (!length)
            return "a name that is not UTF-8";
        if (c >= 0x80 && c <= 0x9F)
            return "a control character";
        at += length;
    }
    return nullptr;
}

// Why `path` (components separated by '/') is not a safe relative path, or nullptr.
inline const char *unsafe_relative_path(std::string_view path)
{
    if (path.empty() || path.size() > kMaxPathBytes)
        return "an empty path or one longer than 1024 bytes";
    size_t components = 0;
    for (size_t start = 0;;)
    {
        const size_t end = path.find('/', start);
        if (const char *why = unsafe_component(path.substr(start, end == path.npos ? path.npos : end - start)))
            return why;
        if (++components > kMaxComponents)
            return "a path deeper than 32 folders";
        if (end == path.npos)
            return nullptr;
        start = end + 1;
    }
}
} // namespace storm_archive
