// A plane over the sea in view (render::EffectsSeaFrame::lid): the renderer draws what lies behind the water from the
// scene's draws that reach under it, cut off there. README.md, "The scene behind the water".
#pragma once

#include "ocean_field.hpp"
#include "storm_glm.h"

#include <optional>

namespace storm::sea
{
// `plane` (xyz its unit normal, w; the side under it positive) that no point of the surface in view rises above:
// level across the view from `eye` along `look`, rising away from the eye where the waves farther out need it, as low
// as they let it. `half_width`: the view's half angle across (radians), with what the camera may turn until it is
// used. None: the eye is among the waves.
struct Lid
{
    glm::vec4 plane;
    float crest; // the height none of those points rises above
};
std::optional<Lid> SeaLid(const ocean::Field &field, const glm::vec3 &eye, const glm::vec3 &look, float half_width);
} // namespace storm::sea
