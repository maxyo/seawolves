// The vertex of a painted ground (EffectsPaintedGround): written by the geometry, read by the painted programs
// (shaders/include/ff_painted.sh). The slots, the roads and the fades are the same at a triangle's three corners.
#pragma once

#include <array>
#include <cstdint>

namespace storm::render
{

struct PaintedVertex
{
    std::array<float, 3> position, normal;
    std::array<uint8_t, 3> weights; // of the first three slots, of 255; the fourth has the rest
    uint8_t fade;                   // the upper road's fade from its edge, as a share of the road's width, of 510
    std::array<uint8_t, 2> slots;   // four layers of the maps' arrays, four bits each, the first lowest
    uint8_t under_fade;
    uint8_t roads;                    // the upper road's material, + 16 the lower one's; 0 none, 1 the first
    std::array<float, 2> uv0, uv1;    // the model's
    std::array<float, 2> road, under; // u across the road 0..1, v along it in its tiles
    bool operator==(const PaintedVertex &) const = default;
};
static_assert(sizeof(PaintedVertex) == 64);

} // namespace storm::render
