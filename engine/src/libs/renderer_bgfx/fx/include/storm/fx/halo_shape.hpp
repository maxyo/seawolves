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

// The box of what of a lamp's surface shines, by its emission map, in the lamp's space.
struct HaloSurface
{
    glm::vec3 lo{}, hi{};
};

struct HaloTriangle
{
    std::array<glm::vec3, 3> corners;
    std::array<glm::vec2, 3> uv;
};

// The shining surface of a lamp whose triangles take their light from `emission` (gamma 2, repeating); null: nothing of
// it shines.
std::optional<HaloSurface> MeasureHaloSurface(std::span<const HaloTriangle> triangles, const TexturePixels &emission);

// How far a glow is drawn, in the deviations of its wide lobe, which is 1/457 of its middle there.
inline constexpr float kHaloDeviations = 3.5f;

// Where the glow of a shining surface lies in the picture: a rectangle of clip space (-1..1) and the deviation of its
// wide lobe there.
struct HaloRegion
{
    glm::vec2 lo{}, hi{}, deviation{};
};
// `clip`: the lamp's space to clip space (row vectors, w the distance ahead); `size`: the glow's, world units; `scale`:
// a world unit at the distance 1 in clip space. Null: out of the picture.
std::optional<HaloRegion> SurfaceHaloRegion(const HaloSurface &surface, const std::array<float, 16> &clip, float size,
                                            const std::array<float, 2> &scale);

// Where a lamp glows that has no shining surface of its own: at its model's lights (its flames), those nearer to each
// other than `apart` as one, in their middle.
std::vector<glm::vec3> HaloPoints(std::span<const glm::vec3> lights, float apart);

// A glow at the distance d from its centre, in shares of its light: core e^(-core_rate d^2) + wide e^(-wide_rate d^2).
struct HaloShape
{
    float core = 0.0f, core_rate = 0.0f;
    float wide = 0.0f, wide_rate = 0.0f;
};
// The glow of size `size` round a point.
HaloShape MakeHaloShape(float size);
// How far a glow is drawn: its wide lobe, faded out over the last part of the way, is nothing there.
float HaloReach(const HaloShape &shape);
// The shape with each of its lobes at least `deviation` wide, giving the same light.
HaloShape HaloAtLeast(const HaloShape &shape, float deviation);

} // namespace storm::fx
