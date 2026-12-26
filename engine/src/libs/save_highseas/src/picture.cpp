#include "storm/save_highseas/picture.hpp"

#include <memory>
#include <utility>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#include <stb/stb_image.h>

namespace storm::save_highseas
{
std::vector<uint8_t> decodePicture(std::span<const uint8_t> picture, std::string &error)
{
    const auto format = pictureFormat(picture);
    if (!format || *format == PictureFormat::None)
    {
        error = "its picture of " + std::to_string(picture.size()) + " bytes is neither a JPEG nor 960x540 pixels";
        return {};
    }
    std::vector<uint8_t> pixels;
    if (*format == PictureFormat::Bgra960x540)
        pixels.assign(picture.begin(), picture.end());
    else
    {
        const auto *const data = picture.data();
        const int size = static_cast<int>(picture.size());
        int width = 0, height = 0, stored = 0;
        // The size first: a picture of another size is refused before its pixels take memory.
        if (!stbi_info_from_memory(data, size, &width, &height, &stored))
        {
            error = std::string("its JPEG picture does not decode (") + stbi_failure_reason() + ")";
            return {};
        }
        if (width != int{kPictureWidth} || height != int{kPictureHeight})
        {
            error = "its JPEG picture is " + std::to_string(width) + "x" + std::to_string(height) + ", not 960x540";
            return {};
        }
        const std::unique_ptr<stbi_uc, void (*)(void *)> decoded(
            stbi_load_from_memory(data, size, &width, &height, &stored, 4), stbi_image_free);
        if (!decoded)
        {
            error = std::string("its JPEG picture does not decode (") + stbi_failure_reason() + ")";
            return {};
        }
        pixels.assign(decoded.get(), decoded.get() + kRawPictureBytes);
        for (size_t i = 0; i < pixels.size(); i += 4)
            std::swap(pixels[i], pixels[i + 2]);
    }
    for (size_t i = 3; i < pixels.size(); i += 4)
        pixels[i] = 0xff;
    return pixels;
}
} // namespace storm::save_highseas
