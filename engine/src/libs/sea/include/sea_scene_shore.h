// The shore a place gives its sea (README.md "Shore"): set by the place that loads (a location, the sea island),
// read by SEA. Game thread only.
#pragma once

#include "storm_glm.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace storm::sea
{
// The sea island's land: a square grid of cells (1 land, 0 water), cell (x, z) covering x0 + x * step_x ...
struct SceneLand
{
    uint32_t size = 0;
    float x0 = 0.0f, z0 = 0.0f, step_x = 0.0f, step_z = 0.0f;
    std::vector<uint8_t> land;
};

// The place's models are loaded from `models_dir` (under resource\models): when its folder holds a surf map named
// after it (<models_dir>\<folder>_surf.json, as its foliage and probes are) and the place has none yet, it is the
// place's.
void OfferSceneSurf(std::string_view models_dir);
void SetSceneLand(SceneLand land);
// The place's sea floor: the triangles (world space, three corners each) of the objects its material files mark as
// one. The water over it takes the colour of shallow water (README.md "Sea floor").
void SetSceneSeaFloor(std::vector<glm::vec3> triangles);
// The place's shore ground: the triangles (world space, three corners each) of the objects its material files mark as
// wetted by the sea, the ground the swash of a game's FFT settings runs up (sea::ocean::Shore::Ground).
void SetSceneShoreGround(std::vector<glm::vec3> triangles);
// The place is a location: its sea draws the caustics of a game's FFT settings under its water, as that engine does
// only there, and the long waves of a sea made by the wind alone do not reach it (README.md "A location's sea") unless
// it stands in the open sea.
void SetSceneLocation(bool open_sea);
// The place is gone: its surf map, land and sea floor with it.
void ClearSceneShore();
} // namespace storm::sea
