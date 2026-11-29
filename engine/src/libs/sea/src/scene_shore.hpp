// What sea_scene_shore.h's setters hold, for SEA: the place's surf map and land, and a revision that changes with them.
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
    uint64_t revision = 0;
};
const SceneShore &CurrentSceneShore();
} // namespace storm::sea
