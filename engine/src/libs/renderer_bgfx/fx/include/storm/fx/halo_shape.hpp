// The shape of a lamp's glow (halos.hpp draws it): what of it shines, and the two lobes the glow falls off in. Design:
// fx/README.md, "Lamp halos".
#pragma once

#include "storm/fx/texture_pixels.hpp"

#include <storm_glm.h>

#include <array>
#include <optional>
#include <span>
#include <vector>

namespace storm::fx
{

// One piece of a lamp's surface that shines, by its emission map: a flame, one of a post's lanterns.
struct HaloEmitter
{
    glm::vec3 middle{}; // of its light, in the triangles' space
    float area = 0.0f;  // square world units, each weighted by the light it gives off (1: a white texel at strength 1)
    float variance = 0.0f; // of the shining places round their middle, along one axis
};

struct HaloTriangle
{
    std::array<glm::vec3, 3> corners;
    std::array<glm::vec2, 3> uv;
};

// The emitters of a lamp whose triangles take their light from `emission` (gamma 2, repeating), times `strength`:
// places nearer to each other than `apart` are one. None: nothing of it shines.
std::vector<HaloEmitter> MeasureHaloEmitters(std::span<const HaloTriangle> triangles, const TexturePixels &emission,
                                             float strength, float apart);

// Where a lamp glows that has no shining surface of its own: at its model's lights (its flames), those nearer to each
// other than `apart` as one, in their middle.
std::vector<glm::vec3> HaloPoints(std::span<const glm::vec3> lights, float apart);

// A glow at the distance d from its centre, in shares of its light: core e^(-core_rate d^2) + wide e^(-wide_rate d^2).
struct HaloShape
{
    float core = 0.0f, core_rate = 0.0f;
    float wide = 0.0f, wide_rate = 0.0f;
};
// The glow of size `size`: round a point (no emitter), or what the lamp's shining surface comes to blurred by two
// Gaussians, which grows with that surface: a small flame glows little however large its glow is.
HaloShape MakeHaloShape(float size, const std::optional<HaloEmitter> &emitter);
// How far a glow is drawn: its wide lobe, faded out over the last part of the way, is nothing there.
float HaloReach(const HaloShape &shape);
// The shape with each of its lobes at least `deviation` wide, giving the same light.
HaloShape HaloAtLeast(const HaloShape &shape, float deviation);

} // namespace storm::fx
