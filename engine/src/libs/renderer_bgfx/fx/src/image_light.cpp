#include "storm/fx/image_light.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string_view>

namespace storm::fx
{
namespace
{
// A cube face's texel at (u, v) in -1..1 (v down) as a direction, y up, in the order of a cmft strip.
glm::vec3 FaceDirection(int face, float u, float v)
{
    switch (face)
    {
    case 0:
        return {1.0f, -v, -u};
    case 1:
        return {-1.0f, -v, u};
    case 2:
        return {u, 1.0f, v};
    case 3:
        return {u, -1.0f, -v};
    case 4:
        return {u, -v, 1.0f};
    default:
        return {-u, -v, -1.0f};
    }
}

float Rgbe(uint8_t mantissa, uint8_t exponent)
{
    return exponent ? std::ldexp(float(mantissa), int(exponent) - 136) : 0.0f;
}
} // namespace

std::optional<ImageLight> StripImageLight(std::span<const float> rgb, uint32_t width, uint32_t height,
                                          std::string &error)
{
    if (height == 0 || width != 6 * height || rgb.size() != size_t(width) * height * 3)
    {
        error = std::to_string(width) + "x" + std::to_string(height) +
                " is not a strip of six square cube faces (width six times the height)";
        return std::nullopt;
    }
    glm::dvec3 above{0.0}, below{0.0};
    double above_weight = 0.0, below_weight = 0.0;
    const uint32_t side = height;
    for (int face = 0; face < 6; ++face)
        for (uint32_t y = 0; y < side; ++y)
            for (uint32_t x = 0; x < side; ++x)
            {
                const float u = (float(x) + 0.5f) / float(side) * 2.0f - 1.0f;
                const float v = (float(y) + 0.5f) / float(side) * 2.0f - 1.0f;
                const glm::vec3 d = FaceDirection(face, u, v);
                const float length = glm::length(d);
                // The texel's solid angle (up to the face's constant) times the cosine to the vertical.
                const double weight = double(d.y) / double(length * length * length * length);
                const float *t = &rgb[(size_t(y) * width + size_t(face) * side + x) * 3];
                const glm::dvec3 radiance{t[0], t[1], t[2]};
                if (weight > 0.0)
                    above += radiance * weight, above_weight += weight;
                else
                    below -= radiance * weight, below_weight -= weight;
            }
    return ImageLight{glm::vec3(above / above_weight), glm::vec3(below / below_weight)};
}

std::optional<RadianceImage> ParseRadiance(std::span<const uint8_t> file, std::string &error)
{
    const std::string_view text(reinterpret_cast<const char *>(file.data()), file.size());
    size_t at = 0;
    const auto line = [&]() -> std::optional<std::string_view> {
        const size_t end = text.find('\n', at);
        if (end == std::string_view::npos)
            return std::nullopt;
        const std::string_view out = text.substr(at, end - at);
        at = end + 1;
        return out;
    };
    std::optional<std::string_view> header = line();
    if (!header || !(header->starts_with("#?RADIANCE") || header->starts_with("#?RGBE")))
    {
        error = "not a Radiance image";
        return std::nullopt;
    }
    while ((header = line()) && !header->empty())
        if (header->starts_with("FORMAT=") && *header != "FORMAT=32-bit_rle_rgbe")
        {
            error = "pixel format " + std::string(header->substr(7)) + " (only 32-bit_rle_rgbe is read)";
            return std::nullopt;
        }
    const std::optional<std::string_view> size = line();
    RadianceImage image;
    if (!size || std::sscanf(std::string(*size).c_str(), "-Y %u +X %u", &image.height, &image.width) != 2 ||
        image.width == 0 || image.height == 0)
    {
        error = "image size '" + std::string(size.value_or("")) + "' (only -Y <rows> +X <columns> is read)";
        return std::nullopt;
    }
    image.rgb.resize(size_t(image.width) * image.height * 3);
    std::vector<uint8_t> row(size_t(image.width) * 4);
    for (uint32_t y = 0; y < image.height; ++y)
    {
        const bool encoded = at + 4 <= file.size() && file[at] == 2 && file[at + 1] == 2 &&
                             (uint32_t(file[at + 2]) << 8 | file[at + 3]) == image.width && image.width >= 8 &&
                             image.width < 32768;
        if (encoded)
        {
            // Each channel of the row in turn: a count above 128 repeats the next byte, else that many bytes follow.
            at += 4;
            for (int c = 0; c < 4; ++c)
                for (uint32_t x = 0; x < image.width;)
                {
                    if (at >= file.size())
                        break;
                    const uint8_t count = file[at++];
                    const uint32_t n = count > 128 ? count - 128u : count;
                    if (n == 0 || x + n > image.width || at + (count > 128 ? 1 : n) > file.size())
                    {
                        error = "row " + std::to_string(y) + " is corrupt";
                        return std::nullopt;
                    }
                    for (uint32_t i = 0; i < n; ++i, ++x)
                        row[size_t(x) * 4 + size_t(c)] = file[count > 128 ? at : at + i];
                    at += count > 128 ? 1 : n;
                }
        }
        else
        {
            if (at + row.size() > file.size())
            {
                error = "the file ends at row " + std::to_string(y);
                return std::nullopt;
            }
            std::copy_n(file.begin() + std::ptrdiff_t(at), row.size(), row.begin());
            at += row.size();
        }
        for (uint32_t x = 0; x < image.width; ++x)
            for (int c = 0; c < 3; ++c)
                image.rgb[(size_t(y) * image.width + x) * 3 + size_t(c)] =
                    Rgbe(row[size_t(x) * 4 + size_t(c)], row[size_t(x) * 4 + 3]);
    }
    return image;
}

std::optional<ImageLight> ReadImageLight(const std::filesystem::path &path, std::string &error)
{
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
    {
        error = "cannot be opened";
        return std::nullopt;
    }
    const std::vector<uint8_t> file{std::istreambuf_iterator<char>(stream), {}};
    const std::optional<RadianceImage> image = ParseRadiance(file, error);
    return image ? StripImageLight(image->rgb, image->width, image->height, error) : std::nullopt;
}

} // namespace storm::fx
