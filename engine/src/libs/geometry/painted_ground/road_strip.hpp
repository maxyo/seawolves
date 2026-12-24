// A road's surface along the curve through its nodes, as triangles seen from above.
#pragma once

#include <storm/scene_data/scene_data.hpp>
#include <storm_glm.h>

#include <array>
#include <vector>

namespace storm::geometry::painted_ground
{

struct RoadTriangle
{
    std::array<glm::dvec2, 3> at; // x, z, counter-clockwise
    std::array<double, 3> height;
    std::array<glm::dvec2, 3> uv; // across 0..1, along in tiles
};

// Caribbean Legend's road: a Catmull-Rom curve in at least 4 steps a segment, 3 a metre, the road level across; rows
// up to 4 m apart become one where its edges stay within a centimetre of them. The nodes' x is mirrored against the
// models', as all of the painting's; the triangles are in the models' space.
std::vector<RoadTriangle> RoadStrip(const scene_data::RoadPath &road);

inline double Cross(glm::dvec2 a, glm::dvec2 b)
{
    return a.x * b.y - a.y * b.x;
}

} // namespace storm::geometry::painted_ground
