// fx::ParseCloudFile on invented files: which channel of which map lands where in the sky's cubes, the responses
// squared as the game's sky squares them, the level by the face asked for, and files of another kind refused.
#include "storm/fx/cloud_file.hpp"

#include <catch2/catch.hpp>

#include <cmath>
#include <map>
#include <string>

namespace
{
using Bytes = std::vector<uint8_t>;

void Put32(Bytes &out, uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        out.push_back(uint8_t(v >> (8 * i)));
}

// A BC5 cube of `size` texels a side and `levels` levels whose every texel of face f at level l holds
// value(f, l, channel) in its two channels.
template <typename Value> Bytes Bc5Cube(uint32_t size, uint32_t levels, Value value)
{
    Bytes out = {'D', 'D', 'S', ' '};
    const uint32_t header[31] = {124, 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000, size, size, 0, 0, levels};
    for (int i = 0; i < 31; ++i)
        Put32(out, i < 7 ? header[i] : 0u);
    // The pixel format (at 76): its size, FOURCC, "DX10"; the caps (at 108): a complex mipmapped cube of six faces.
    for (const auto &[at, v] :
         std::map<size_t, uint32_t>{{76, 32}, {80, 0x4}, {84, 0x30315844}, {108, 0x401008}, {112, 0xFE00}})
        for (int i = 0; i < 4; ++i)
            out[at + size_t(i)] = uint8_t(v >> (8 * i));
    for (const uint32_t v : {83u, 3u, 0x4u, 1u, 0u}) // BC5_UNORM, a 2D texture, a cube, one of them
        Put32(out, v);
    for (uint32_t face = 0; face < 6; ++face)
        for (uint32_t level = 0, s = size; level < levels; ++level, s = std::max(s / 2, 1u))
            for (uint32_t block = 0; block < std::max(s / 4, 1u) * std::max(s / 4, 1u); ++block)
                for (int channel = 0; channel < 2; ++channel)
                {
                    // Both end points the value, every index 0: the block is that value throughout.
                    const uint8_t v = value(face, level, channel);
                    const uint8_t block_bytes[8] = {v, v, 0, 0, 0, 0, 0, 0};
                    out.insert(out.end(), block_bytes, block_bytes + 8);
                }
    return out;
}

const char *kManifest = R"({"format": "bmsky", "version": 1, "model": "scalar-six-way-v1",
    "orientation": "HSE-D3D-cube", "radiance": "premultiplied-linear", "hasAmbient": true, "lightScale": 3.0,
    "ambientScale": 0.5})";

// A file whose map m holds 40 m + 10 l + f in its first channel and 200 + 10 l + f in its second (m 3: the coverage
// 250 + f and the ambient 100 + f at every level).
std::map<std::string, Bytes> File(const std::string &manifest)
{
    std::map<std::string, Bytes> files;
    files["manifest.json"] = Bytes(manifest.begin(), manifest.end());
    const char *names[4] = {"maps/positiveXY.dds", "maps/positiveZ_negativeX.dds", "maps/negativeYZ.dds",
                            "maps/coverage_ambient.dds"};
    for (uint32_t m = 0; m < 4; ++m)
        files[names[m]] = Bc5Cube(16, 3, [m](uint32_t f, uint32_t l, int c) {
            if (m == 3)
                return uint8_t(c == 0 ? 250 + f : 100 + f);
            return uint8_t(c == 0 ? 40 * m + 10 * l + f : 200 + 10 * l + f);
        });
    return files;
}

std::optional<storm::fx::CloudFile> Parse(const std::map<std::string, Bytes> &files, int face, std::string &error)
{
    return storm::fx::ParseCloudFile(
        [&](const std::string &name, std::string &problem) -> std::optional<Bytes> {
            const auto found = files.find(name);
            if (found == files.end())
            {
                problem = "no entry " + name;
                return std::nullopt;
            }
            return found->second;
        },
        face, error);
}
} // namespace

TEST_CASE("a cloud file's maps fill the sky's two cubes")
{
    std::string error;
    const auto file = Parse(File(kManifest), 4, error);
    INFO(error);
    REQUIRE(file);
    CHECK((file->cube.size == 4 && file->cube.radiance_scale == 3.0f && file->ambient_scale == 0.5f &&
           file->has_ambient));
    REQUIRE(file->cube.a.size() == size_t(6 * 4 * 4 * 4));
    // A response stored as `stored` is its square (cloud_cubes.hpp's encoding in the cubes).
    const auto squared = [](uint8_t channel, uint32_t stored) {
        const float want = float(stored * stored) / (255.0f * 255.0f);
        return std::fabs(storm::fx::DecodeResponse(channel) - want) <= 0.02f * want + 0.0002f; // one sRGB step
    };
    for (uint32_t f = 0; f < 6; ++f)
    {
        // Level 2 (4 texels a side) of 16: +x, +y, +z, the coverage in A; -x, -y, -z, the ambient in B.
        const size_t at = size_t(f) * 4 * 4 * 4 + 5 * 4;
        const uint32_t level = 20;
        CHECK((squared(file->cube.a[at], level + f) && squared(file->cube.a[at + 1], 200 + level + f) &&
               squared(file->cube.a[at + 2], 40 + level + f) && file->cube.a[at + 3] == 250 + f));
        CHECK((squared(file->cube.b[at], 200 + level + f) && squared(file->cube.b[at + 1], 80 + level + f) &&
               squared(file->cube.b[at + 2], 200 + level + f) && file->cube.b[at + 3] == 100 + f));
    }
    // A face larger than the file's: its largest level.
    const auto whole = Parse(File(kManifest), 512, error);
    REQUIRE(whole);
    CHECK((whole->cube.size == 16 && whole->cube.a[0] == 0 && squared(whole->cube.b[1], 80)));
}

TEST_CASE("a cloud file of another kind is refused")
{
    std::string manifest = kManifest;
    manifest.replace(manifest.find("scalar-six-way-v1"), 17, "volume-v2");
    std::string error;
    CHECK_FALSE(Parse(File(manifest), 4, error));
    CHECK(error.find("model") != std::string::npos);

    auto files = File(kManifest);
    files.erase("maps/negativeYZ.dds");
    CHECK_FALSE(Parse(files, 4, error));
    CHECK(error.find("negativeYZ") != std::string::npos);
}
