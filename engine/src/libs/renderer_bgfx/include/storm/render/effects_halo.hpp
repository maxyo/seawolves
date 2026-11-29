#pragma once

#include <array>

namespace storm::render
{

// A lamp's glow round a point of its object (Caribbean Legend's "fonar", scene_data::Fonar): a soft corona drawn
// where the point is not hidden, seen up to max_distance.
struct EffectsHalo
{
    std::array<float, 3> centre{}; // object space: the object's centre and the material's offset
    float size = 0.0f;             // world units
    std::array<float, 3> color{};  // times the intensity
    float max_distance = 0.0f;
};

} // namespace storm::render
