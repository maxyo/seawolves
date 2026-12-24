// What sea_scene_shore.h's setters hold, for SEA: the place's surf map, land and sea floor, and a revision that changes
// with them.
#pragma once

#include "sea_scene_shore.h"
#include "storm/scene_data/scene_data.hpp"

#include <memory>

namespace storm::sea
{
struct SceneShore
{
    std::shared_ptr<const scene_data::SurfMap> surf;
    std::shared_ptr<const SceneLand> land;
    std::shared_ptr<const std::vector<glm::vec3>> floor;  // SetSceneSeaFloor's triangles
    std::shared_ptr<const std::vector<glm::vec3>> ground; // SetSceneShoreGround's triangles
    uint64_t revision = 0;
    bool location = false; // SetSceneLocation
    bool open_sea = false; // its `open_sea`

    // The open sea's long waves do not reach the place.
    bool Sheltered() const
    {
        return location && !open_sea;
    }
};
const SceneShore &CurrentSceneShore();
} // namespace storm::sea
