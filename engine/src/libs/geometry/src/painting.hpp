// The painting of a folder of models: its terrain-paint.json and spline-roads.json.
#pragma once

#include <storm/scene_data/scene_data.hpp>

#include <vector>

namespace storm::geometry
{

struct Painting
{
    scene_data::TerrainPaint paint;
    std::vector<scene_data::RoadPath> roads;
};

} // namespace storm::geometry
