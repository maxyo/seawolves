// The points of a place where items lie to be taken (Caribbean Legend, resource/ini/pickups/<location>.json), as the
// game's scripts read them: MSG_LOCATION_EX_MSG "LoadWorldPickups". The scripts choose the item, draw it and remember
// what was taken.
#pragma once

#include "attributes.h"
#include "storm/scene_data/scene_data.hpp"

#include <span>

namespace storm::location
{

// Replaces the content of `into` by a child for each point, named by its id: x, y, z; the axes vx, vy, vz, as a
// locator has them; respawnHours; items, a child for each with the item's id as its value.
void WriteWorldPickups(std::span<const scene_data::WorldPickup> points, ATTRIBUTES &into);

} // namespace storm::location
