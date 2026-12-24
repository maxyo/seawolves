#pragma once

#include "storm/fx/halo_shape.hpp"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace storm::render
{

// A lamp's glow (Caribbean Legend's "fonar", scene_data::Fonar): a soft corona, seen up to max_distance while the lamp
// is not hidden: round every shining piece of the lamp's surface, or round one point.
struct EffectsHalo
{
    std::array<float, 3> centre{}; // a lamp object's: its space (centre and offset); a light's: absolute world
    float size = 0.0f;             // units of its space (fx::MakeHaloShape)
    float body = 0.0f;             // the lamp's own half size round the point, which does not hide it
    std::array<float, 3> color{};  // times the intensity
    float max_distance = 0.0f;
    // A lamp object's light type (its prefab's light_group): the glow shows while the place's schedule lights that
    // type, as the light does; empty: always.
    std::string group;
    // What of the lamp shines, by its emission map: the glow is that surface's, blurred, and stands where it is, not
    // round `centre`. Null: a point's glow.
    std::optional<std::vector<fx::HaloEmitter>> emitters = std::nullopt;
};

} // namespace storm::render
