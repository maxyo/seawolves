// The shape of a lamp's glow (halos.hpp draws it): what of it shines, and the two lobes the glow falls off in. Design:
// fx/README.md, "Lamp halos".
#pragma once

#include "storm/fx/texture_pixels.hpp"

#include <storm_glm.h>

#include <array>
#include <optional>
#include <span>

namespace storm::fx
{

// What of a lamp's surface shines, by its emission map.
struct HaloEmitter
{
    float area = 0.0f; // square world units, each weighted by the light it gives off (1: a white texel at strength 1)
    float variance = 0.0f; // of the shining places round their middle, along one axis
};

struct HaloTriangle
{
    std::array<glm::vec3, 3> corners;
    std::array<glm::vec2, 3> uv;
};

// The emitter of a lamp whose triangles take their light from `emission` (gamma 2, repeating), times `strength`.
HaloEmitter MeasureHaloEmitter(std::span<const HaloTriangle> triangles, const TexturePixels &emission, float strength);

// A glow at the distance d from its centre, in shares of its light: core e^(-core_rate d^2) + wide e^(-wide_rate d^2).
struct HaloShape
{
    float core = 0.0f, core_rate = 0.0f;
    float wide = 0.0f, wide_rate = 0.0f;
};
// The glow of size `size`: round a point (no emitter), or what the lamp's shining surface comes to blurred by two
// Gaussians, which grows with that surface: a small flame glows little however large its glow is.
HaloShape MakeHaloShape(float size, const std::optional<HaloEmitter> &emitter);

} // namespace storm::fx
