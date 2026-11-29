// The light an environment image (a Radiance .hdr cube) gives faces looking up and down: Caribbean Legend's diffuse
// light from an hour's "hdr_texture" where its engine lights by the image instead of its procedural sky.
#pragma once

#include <storm_glm.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace storm::fx
{

// The cosine-weighted mean radiance over the upper and the lower hemisphere (y up), linear: what that engine's
// irradiance cube (radiance convolved, divided by pi) holds for a face looking straight up and straight down.
struct ImageLight
{
    glm::vec3 above{0.0f}, below{0.0f};
};

// From linear RGB texels (three floats each, rows top first) of a horizontal strip of six square cube faces in the
// order +x, -x, +y, -y, +z, -z (cmft's "hstrip", the layout that game ships); nothing with `error` set for an image
// of another shape.
std::optional<ImageLight> StripImageLight(std::span<const float> rgb, uint32_t width, uint32_t height,
                                          std::string &error);

// Linear RGB texels of a Radiance RGBE image (flat or run-length encoded scanlines, rows top first).
struct RadianceImage
{
    uint32_t width = 0, height = 0;
    std::vector<float> rgb;
};
std::optional<RadianceImage> ParseRadiance(std::span<const uint8_t> file, std::string &error);

// The light of the .hdr file at `path`.
std::optional<ImageLight> ReadImageLight(const std::filesystem::path &path, std::string &error);

} // namespace storm::fx
