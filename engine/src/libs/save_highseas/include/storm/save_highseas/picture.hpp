// The picture of a save of Caribbean Legend's own engine: which form it has, and its pixels.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace storm::save_highseas
{
// Every picture the game writes is of this size: a JPEG, or the raw pixels (blue, green, red, alpha).
inline constexpr uint32_t kPictureWidth = 960, kPictureHeight = 540;
inline constexpr uint32_t kRawPictureBytes = kPictureWidth * kPictureHeight * 4;

enum class PictureFormat : uint8_t
{
    None,
    Jpeg,
    Bgra960x540,
};

// The form of a description's picture by its first bytes and its size, as the game tells them; empty when it is none
// of the game's.
inline std::optional<PictureFormat> pictureFormat(std::span<const uint8_t> picture)
{
    if (picture.empty())
        return PictureFormat::None;
    if (picture.size() >= 3 && picture[0] == 0xff && picture[1] == 0xd8 && picture[2] == 0xff)
        return PictureFormat::Jpeg;
    if (picture.size() == kRawPictureBytes)
        return PictureFormat::Bgra960x540;
    return std::nullopt;
}

// The picture's kPictureWidth x kPictureHeight opaque pixels (blue, green, red, alpha), or empty with the reason in
// `error`: no picture of the game's, a JPEG that does not decode or is of another size.
std::vector<uint8_t> decodePicture(std::span<const uint8_t> picture, std::string &error);
} // namespace storm::save_highseas
