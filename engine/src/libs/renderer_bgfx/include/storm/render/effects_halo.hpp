#pragma once

#include "storm/fx/halo_shape.hpp"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace storm::render
{

// A lamp's glow (Caribbean Legend's "fonar", scene_data::Fonar): a soft corona, seen up to max_distance while the lamp
// is not hidden: of the lamp's shining surface, or round its points.
struct EffectsHalo
{
    std::vector<glm::vec3> points; // a lamp object's: its space; a light's: absolute world
    float size = 0.0f;             // units of its space (fx::MakeHaloShape)
    float body = 0.0f;             // the lamp's own half size round the point, which does not hide it
    // A lamp object whose model names no light: its glow stands at the place's light nearest to its point within this
    // of it (units of its space), at the point only without one. 0: the points are the flames.
    float light_within = 0.0f;
    std::array<float, 3> color{}; // times the intensity
    float max_distance = 0.0f;
    // A lamp object's light type (its prefab's light_group): the glow shows while the place's schedule lights that
    // type, as the light does; empty: always.
    std::string group;
    // What of the lamp shines, by its emission map: the glow is of what the camera sees of it, blurred
    // (fx::SurfaceHalos), not at `points`, of which there are none then. Null: the points' glow.
    std::optional<fx::HaloSurface> surface = std::nullopt;
};

} // namespace storm::render
