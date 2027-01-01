// The shape of a rope between its ends: a point, rings of vertices along its sagging line, a point.
#pragma once

#include "rigging_vertices.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>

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

// Writes the (segments + 1) * Edges * 2 triangles over the vertices of SetRopeVertices, the first of them `vertex`.
// It counts from the vertex the ship's draw starts at: all ships' ropes together are more than 16 bits count.
template <size_t Edges> void SetRopeIndices(uint16_t *index, uint32_t vertex, int segments)
{
    const auto triangle = [&](size_t a, size_t b, size_t c) {
        for (const size_t corner : {a, b, c})
            *index++ = static_cast<uint16_t>(vertex + corner);
    };
    for (size_t edge = 0; edge < Edges; edge++)
        triangle(0, 1 + edge, 1 + (edge + 1) % Edges);
    vertex++;
    for (int segment = 0; segment < segments; segment++, vertex += Edges)
        for (size_t edge = 0; edge < Edges; edge++)
        {
            const size_t next = (edge + 1) % Edges;
            triangle(edge, edge + Edges, next);
            triangle(next, edge + Edges, next + Edges);
        }
    for (size_t edge = 0; edge < Edges; edge++)
        triangle(edge, 1, (edge + 1) % Edges);
}
} // namespace storm::rigging
