// A baked cloud layer file (.bmsky, Caribbean Legend 2.0) read into the cubes the sky draws (README.md, "Sky").
#pragma once

#include "storm/fx/cloud_cubes.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace storm::fx
{

// One layer: `cube.a` the response to light from +x, +y, +z (premultiplied by the opacity) with the opacity in alpha,
// `cube.b` the response from -x, -y, -z with the ambient response in alpha (cloud_cubes.hpp's encoding);
// `cube.radiance_scale` the file's light scale.
struct CloudFile
{
    CloudCube cube;
    float ambient_scale = 1.0f;
    bool has_ambient = false;
};

// The largest face the sky takes from a file: the sky's ~90 degrees across a phone's 1080..2400 pixels are 2..5 pixels
// a texel at 512; two RGBA8 cubes of one level are 12.6 MB a layer (the files bake 1024..2048).
inline constexpr int kCloudFileFace = 512;

// The bytes of a file's entry by name; nothing when it has none (`error` says why).
using CloudFileEntry = std::function<std::optional<std::vector<uint8_t>>(const std::string &name, std::string &error)>;

// The layer of the file whose entries `entry` gives, at the largest level whose face is at most `face` texels; nothing
// with `error` set for a file of another kind or version, or a map that is missing or not a cube.
std::optional<CloudFile> ParseCloudFile(const CloudFileEntry &entry, int face, std::string &error);
// The same from the file at `path` (a zip archive).
std::optional<CloudFile> ReadCloudFile(const std::filesystem::path &path, int face, std::string &error);

} // namespace storm::fx
