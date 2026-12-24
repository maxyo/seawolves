#pragma once

#include "storm/fx/halo_shape.hpp"

#include <array>
#include <optional>
#include <string>

namespace storm::render
{

// A lamp's glow round a point of its object (Caribbean Legend's "fonar", scene_data::Fonar): a soft corona drawn
// where the point is not hidden, seen up to max_distance.
struct EffectsHalo
{
    std::array<float, 3> centre{}; // a lamp object's: its space (centre and offset); a light's: absolute world
    float size = 0.0f;             // world units (fx::MakeHaloShape)
    std::array<float, 3> color{};  // times the intensity
    float max_distance = 0.0f;
    // A lamp object's light type (its prefab's light_group): the glow shows while the place's schedule lights that
    // type, as the light does; empty: always.
    std::string group;
    // What of the lamp shines, by its emission map: the glow is that surface's, blurred. None: a point's glow.
    std::optional<fx::HaloEmitter> emitter = std::nullopt;
};

} // namespace storm::render
