// The shape of a rope between its ends: a point, rings of vertices along its sagging line, a point.
#pragma once

#include "rigging_vertices.hpp"

#include <cmath>
#include <cstddef>

namespace storm::rigging
{
// How far the middle of a swaying rope hangs from the straight line. `deep` and `turn` are the sway's phases, the rest
// the rope's and the game's settings.
inline glm::vec3 RopeSag(float wave, float min_deep, float var_deep, float var_turn, float deep, float turn)
{
    const float depth = wave * (min_deep + var_deep * std::sin(deep));
    return {depth * std::sin(var_turn * std::sin(turn)), depth, 0.0f};
}

// Writes the positions of 2 + (segments + 1) * Edges vertices from `vertex` on. `joint` is the step from an end to its
// ring's centre, `ring` the vertices about that centre; `sag` is null for a rope that does not sway.
template <size_t Edges>
void SetRopeVertices(const Vertices &vertices, uint32_t vertex, const glm::vec3 &begin, const glm::vec3 &end,
                     const glm::vec3 &joint, const glm::vec3 (&ring)[Edges], int segments, const glm::vec3 *sag)
{
    vertices.SetPosition(vertex++, begin);
    glm::vec3 centre = begin + joint;
    const glm::vec3 step = (end - centre - joint) / static_cast<float>(segments);
    const glm::vec3 bend = sag ? *sag * (4.f / static_cast<float>(segments * segments)) : glm::vec3(0.0f);
    for (int segment = 0; segment <= segments; segment++)
    {
        glm::vec3 at = centre;
        if (sag)
            at += bend * static_cast<float>(segment * (segments - segment));
        for (const glm::vec3 &offset : ring)
            vertices.SetPosition(vertex++, at + offset);
        centre += step;
    }
    vertices.SetPosition(vertex, end);
}
} // namespace storm::rigging
