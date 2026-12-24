// What GEOM tells the renderer about an object that bends in the wind (render::SetEffectsSway in effects.hpp).
#pragma once

#include <cstdint>

namespace storm::render
{

// How the vertices of the draws that follow bend in the wind (renderer_bgfx README, "Wind"); null: they stand still.
// Plant and Tent: a game's marks (its material's animation, the vertex colours and second texture coordinates).
// Height: a game without marks, a plant told by its texture (with Settings::sway_guess), bent by its height above the
// object's lowest point (model space, y up).
struct EffectsSway
{
    enum class Kind : uint8_t
    {
        Plant,
        Tent,
        Height,
        Foliage, // an instanced tree of the foliage (render/instances.hpp): its vertices carry their leaf card's anchor
    };
    Kind kind = Kind::Plant;
    float base = 0.0f, height = 0.0f; // Height: the object's lowest y and its extent
    // Foliage (the game's foliage.json): the wind's gain, the trunk's lean's, the boughs' sway's, the leaves'
    // flutter's, the clock's speed, the distance where the motion's detail ends, and whether all motion fades out there
    // (islands from the sea).
    float wind_scale = 0.0f, trunk_motion = 0.0f, branch_motion = 0.0f, leaf_motion = 0.0f, speed = 0.0f,
          detail_distance = 0.0f;
    bool fades = false;
};

} // namespace storm::render
