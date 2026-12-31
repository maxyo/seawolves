// How the game's data place an object: a position, Euler angles in degrees (yaw about y, then pitch, then roll about
// the front) and a scale, and its matrix (rows: the axes, as the engine's matrices are).
#pragma once

#include "storm_glm.h"

#include <cmath>

namespace storm::location
{

inline glm::mat4 ComposePlacement(const glm::vec3 &position, const glm::vec3 &rotation, const glm::vec3 &scale)
{
    const glm::vec3 radians = glm::radians(rotation);
    glm::mat4 m = glm::translate(glm::mat4(1.0f), position);
    m = glm::rotate(m, radians.y, glm::vec3(0.0f, 1.0f, 0.0f));
    m = glm::rotate(m, radians.x, glm::vec3(1.0f, 0.0f, 0.0f));
    m = glm::rotate(m, radians.z, glm::vec3(0.0f, 0.0f, 1.0f));
    return glm::scale(m, scale);
}

// The inverse of ComposePlacement.
inline void DecomposePlacement(const glm::mat4 &m, glm::vec3 &rotation, glm::vec3 &scale)
{
    const glm::vec3 x(m[0]), y(m[1]), z(m[2]);
    scale = {glm::length(x), glm::length(y), glm::length(z)};
    const glm::vec3 nx = x / scale.x, ny = y / scale.y, nz = z / scale.z;
    rotation = glm::degrees(glm::vec3(std::atan2(-nz.y, std::sqrt(nx.y * nx.y + ny.y * ny.y)), std::atan2(nz.x, nz.z),
                                      std::atan2(nx.y, ny.y)));
}

} // namespace storm::location
