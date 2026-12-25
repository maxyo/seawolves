// A foam particle's square: two triangles facing the view, turned about its centre.
#pragma once

#include "storm_glm.h"

#include <cmath>
#include <cstdint>

namespace storm::sea_foam
{
inline constexpr int kSquareVertices = 6;

// `centre` is in view space; the vertices are {position, colour, u, v}.
template <class Vertex>
void SetFoamSquare(Vertex (&vertex)[kSquareVertices], const glm::vec3 &centre, float size, float angle, uint32_t color)
{
    const float half = size / 2.0f;
    const float c = half * std::cos(angle), s = half * std::sin(angle);
    const auto corner = [&](float x, float y, float tu, float tv) {
        return Vertex{{centre.x + x, centre.y + y, centre.z}, color, tu, tv};
    };
    const Vertex left_up = corner(-c - s, c - s, 0.0f, 0.0f);
    const Vertex right_down = corner(c + s, s - c, 1.0f, 1.0f);
    vertex[0] = left_up;
    vertex[1] = corner(s - c, -s - c, 0.0f, 1.0f);
    vertex[2] = right_down;
    vertex[3] = left_up;
    vertex[4] = right_down;
    vertex[5] = corner(c - s, s + c, 1.0f, 0.0f);
}
} // namespace storm::sea_foam
