#pragma once

// The unchanged save extension: two little-endian int32 sizes, a terminated description,
// then the original 128x128 A8R8G8B8 image, or a picture as Caribbean Legend's own engine writes it. Views never own
// or modify save data.
#include "hex.hpp"
#include "storm/save_highseas/picture.hpp"

#include <cstdint>
#include <charconv>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace storm::save::thumbnail
{
inline constexpr uint32_t kWidth = 128, kHeight = 128, kBytes = kWidth * kHeight * 4;
inline constexpr std::string_view kPrefix = "save-preview/";

struct Extension
{
    bool valid = false; // the description is readable: the save stays listed and loadable
    std::string_view description;
    std::span<const uint8_t> picture;      // as stored; empty: none (a description-only save or a malformed picture)
    const char *picture_problem = nullptr; // why a picture the record carries is not shown (callers log it)
};

inline Extension Decode(std::span<const uint8_t> extension)
{
    if (extension.size() < 9)
        return {};
    const auto word = [&](size_t at) {
        return uint32_t(extension[at]) | uint32_t(extension[at + 1]) << 8 | uint32_t(extension[at + 2]) << 16 |
               uint32_t(extension[at + 3]) << 24;
    };
    const uint32_t description = word(0), image = word(4);
    if (!description || description > extension.size() - 8 || extension[8 + description - 1] != 0)
        return {};
    const std::string_view text(reinterpret_cast<const char *>(extension.data() + 8), description - 1);
    if (text.find('\0') != text.npos)
        return {};
    // The picture is optional: a record whose picture is of no known form keeps its description
    // (the game refuses to load a save without one), only the picture is dropped.
    Extension result{true, text};
    const size_t rest = extension.size() - 8 - description;
    if (image == 0 && rest == 0)
        return result;
    if (rest != image)
        result.picture_problem = "its picture size does not match the record";
    else if (const auto picture = extension.subspan(8 + description);
             image != kBytes && !save_highseas::pictureFormat(picture))
        result.picture_problem = "its picture is neither 128x128 A8R8G8B8 nor one of the game's own engine";
    else
        result.picture = picture;
    return result;
}

// A record's picture ready for an A8R8G8B8 texture; width 0: none, `problem` says why when the record carries one.
struct Picture
{
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> pixels;
    std::string problem;
};

inline Picture ReadPicture(const Extension &extension)
{
    if (extension.picture_problem)
        return {.problem = extension.picture_problem};
    if (extension.picture.empty())
        return {};
    if (extension.picture.size() == kBytes)
        return {kWidth, kHeight, {extension.picture.begin(), extension.picture.end()}, {}};
    Picture result;
    result.pixels = save_highseas::decodePicture(extension.picture, result.problem);
    if (!result.pixels.empty())
        result.width = save_highseas::kPictureWidth, result.height = save_highseas::kPictureHeight;
    return result;
}

// Copies the picture into the rows of a locked texture of its size.
inline void CopyRows(const Picture &picture, void *bits, size_t pitch)
{
    const size_t row = size_t{picture.width} * 4;
    for (size_t y = 0; y < picture.height; ++y)
        std::memcpy(static_cast<uint8_t *>(bits) + y * pitch, picture.pixels.data() + y * row, row);
}

inline bool Component(std::string_view text)
{
    return !text.empty() && text != "." && text != ".." && text.size() <= 1024 &&
           text.find_first_of("/\\:") == text.npos && text.find('\0') == text.npos;
}

inline std::string Unhex(std::string_view text)
{
    if (text.empty() || text.size() > 2048)
        return {};
    const auto result = FromHex(text);
    return result && Component(*result) ? *result : std::string();
}

// Opening and exact write-time distinguish replaced records and a reopened UI's texture lifetime.
// The provider can read only one record under SAVE, never an arbitrary path from the UI.
inline std::string Source(std::string_view save_path, uint64_t opening, uint64_t written)
{
    if (!save_path.starts_with("SAVE\\"))
        return {};
    save_path.remove_prefix(5);
    const size_t slash = save_path.find('\\');
    if (slash == save_path.npos)
        return {};
    const auto profile = save_path.substr(0, slash), file = save_path.substr(slash + 1);
    if (!Component(profile) || !Component(file))
        return {};
    return std::string(kPrefix) + std::to_string(opening) + "/" + std::to_string(written) + "/" + ToHex(profile) + "/" +
           ToHex(file);
}

inline std::string Path(std::string_view source)
{
    if (!source.starts_with(kPrefix))
        return {};
    source.remove_prefix(kPrefix.size());
    for (int i = 0; i < 2; ++i)
    {
        const size_t slash = source.find('/');
        if (!slash || slash == source.npos || slash > 20 ||
            source.substr(0, slash).find_first_not_of("0123456789") != source.npos)
            return {};
        source.remove_prefix(slash + 1);
    }
    const size_t slash = source.find('/');
    if (slash == source.npos)
        return {};
    const std::string profile = Unhex(source.substr(0, slash)), file = Unhex(source.substr(slash + 1));
    return profile.empty() || file.empty() ? std::string() : "SAVE\\" + profile + "\\" + file;
}

inline std::optional<uint64_t> Written(std::string_view source)
{
    if (Path(source).empty())
        return {};
    source.remove_prefix(kPrefix.size());
    source.remove_prefix(source.find('/') + 1);
    source = source.substr(0, source.find('/'));
    uint64_t result = 0;
    const auto parsed = std::from_chars(source.data(), source.data() + source.size(), result);
    return parsed.ec == std::errc{} && parsed.ptr == source.data() + source.size() ? std::optional(result)
                                                                                   : std::nullopt;
}
} // namespace storm::save::thumbnail
