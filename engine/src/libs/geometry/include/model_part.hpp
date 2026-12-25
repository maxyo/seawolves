// A model placed in a composed one (VGEOMETRY::ComposeModel).
#pragma once

#include "storm_glm.h"

#include <string>

namespace storm::geometry
{

struct ModelPart
{
    std::string model;  // under resource\models, without its extension
    glm::mat4 place;    // in the composed model
    std::string preset; // the look its material file gives it (GEOS::SetTexturePreset); empty: its own
};

} // namespace storm::geometry
