#include "storm/fx/cloud_file.hpp"

#include <zip_archive.hpp>

#include <bimg/bimg.h>
#include <bx/allocator.h>
#include <bx/error.h>
#include <nlohmann/json.hpp>

#include <array>

namespace storm::fx
{
namespace
{
// The six-way responses and the coverage, two to a map (its first and second channel), and where each goes in the
// sky's cubes: cube 0 is A (+x, +y, +z, opacity), cube 1 is B (-x, -y, -z, ambient). The file's horizon map (a cube
// per sun direction of its bake) is not read: the sky lights the clouds by the period terms.
struct Map
{
    const char *name;
    std::array<int, 2> cube, channel;
};
constexpr std::array<Map, 4> kMaps = {{
    {"maps/positiveXY.dds", {0, 0}, {0, 1}},
    {"maps/positiveZ_negativeX.dds", {0, 1}, {2, 0}},
    {"maps/negativeYZ.dds", {1, 1}, {1, 2}},
    {"maps/coverage_ambient.dds", {0, 1}, {3, 3}},
}};

// The string `key` of `manifest` equals `want`; else `error` names it.
bool Is(const nlohmann::json &manifest, const char *key, const char *want, std::string &error)
{
    const auto found = manifest.find(key);
    if (found != manifest.end() && found->is_string() && found->get<std::string>() == want)
        return true;
    error = std::string("manifest ") + key + " is " + (found == manifest.end() ? "missing" : found->dump()) +
            ", not \"" + want + "\"";
    return false;
}
} // namespace

std::optional<CloudFile> ParseCloudFile(const CloudFileEntry &entry, int face, std::string &error)
{
    const std::optional<std::vector<uint8_t>> text = entry("manifest.json", error);
    if (!text)
        return std::nullopt;
    const nlohmann::json manifest = nlohmann::json::parse(text->begin(), text->end(), nullptr, false);
    if (!manifest.is_object())
    {
        error = "manifest.json is not a JSON object";
        return std::nullopt;
    }
    if (!Is(manifest, "format", "bmsky", error) || !Is(manifest, "model", "scalar-six-way-v1", error) ||
        !Is(manifest, "radiance", "premultiplied-linear", error) || !Is(manifest, "orientation", "HSE-D3D-cube", error))
        return std::nullopt;
    const auto number = [&](const char *key) -> std::optional<float> {
        const auto found = manifest.find(key);
        if (found != manifest.end() && found->is_number())
            return found->get<float>();
        error = std::string("manifest ") + key + " is not a number";
        return std::nullopt;
    };
    const auto version = manifest.find("version");
    if (version == manifest.end() || *version != 1)
    {
        error = "manifest version is not 1";
        return std::nullopt;
    }
    const std::optional<float> light = number("lightScale"), ambient = number("ambientScale");
    const auto has_ambient = manifest.find("hasAmbient");
    if (!light || !ambient)
        return std::nullopt;
    if (has_ambient == manifest.end() || !has_ambient->is_boolean())
    {
        error = "manifest hasAmbient is not true or false";
        return std::nullopt;
    }

    // The maps hold the square root of each response (the game's sky squares what it samples); the cubes take the
    // responses themselves.
    std::array<uint8_t, 256> response{};
    for (int v = 0; v < 256; ++v)
        response[size_t(v)] = EncodeResponse(float(v * v) / (255.0f * 255.0f));

    CloudFile out;
    out.cube.radiance_scale = *light;
    out.ambient_scale = *ambient;
    out.has_ambient = has_ambient->get<bool>();
    bx::DefaultAllocator allocator;
    uint32_t side = 0;
    std::vector<uint8_t> rgba;
    for (const Map &map : kMaps)
    {
        const std::optional<std::vector<uint8_t>> bytes = entry(map.name, error);
        if (!bytes)
            return std::nullopt;
        bimg::ImageContainer image{};
        bx::Error parse;
        if (!bimg::imageParse(image, bytes->data(), uint32_t(bytes->size()), &parse) || !parse.isOk() ||
            !image.m_cubeMap || image.m_numLayers != 1 || image.m_width != image.m_height)
        {
            error = std::string(map.name) + " is not a square cube texture";
            return std::nullopt;
        }
        uint8_t lod = 0;
        while (lod + 1 < image.m_numMips && (image.m_width >> lod) > uint32_t(face))
            ++lod;
        const uint32_t size = std::max(image.m_width >> lod, 1u);
        if (side == 0)
        {
            side = size;
            out.cube.size = int(size);
            out.cube.a.assign(size_t(6) * size * size * 4, 0);
            out.cube.b.assign(out.cube.a.size(), 0);
            rgba.resize(size_t(size) * size * 4);
        }
        else if (size != side)
        {
            error =
                std::string(map.name) + " is " + std::to_string(image.m_width) + " texels a side, not as the others";
            return std::nullopt;
        }
        for (uint16_t f = 0; f < 6; ++f)
        {
            bimg::ImageMip mip;
            if (!bimg::imageGetRawData(image, f, lod, bytes->data(), uint32_t(bytes->size()), mip))
            {
                error =
                    std::string(map.name) + " has no level " + std::to_string(lod) + " of face " + std::to_string(f);
                return std::nullopt;
            }
            bimg::imageDecodeToRgba8(&allocator, rgba.data(), mip.m_data, size, size, size * 4, mip.m_format);
            const size_t base = size_t(f) * size * size * 4;
            for (size_t t = 0; t < size_t(size) * size; ++t)
                for (int c = 0; c < 2; ++c)
                {
                    std::vector<uint8_t> &cube = map.cube[size_t(c)] == 0 ? out.cube.a : out.cube.b;
                    const int channel = map.channel[size_t(c)];
                    const uint8_t value = rgba[t * 4 + size_t(c)];
                    cube[base + t * 4 + size_t(channel)] = channel == 3 ? value : response[value];
                }
        }
    }
    return out;
}

std::optional<CloudFile> ReadCloudFile(const std::filesystem::path &path, int face, std::string &error)
{
    const std::optional<zip::Archive> archive = zip::Archive::Open(path, error);
    if (!archive)
        return std::nullopt;
    return ParseCloudFile(
        [&](const std::string &name, std::string &problem) -> std::optional<std::vector<uint8_t>> {
            if (!archive->find(name))
            {
                problem = "no entry " + name;
                return std::nullopt;
            }
            return archive->read(name, problem);
        },
        face, error);
}

} // namespace storm::fx
