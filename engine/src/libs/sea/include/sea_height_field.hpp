#pragma once

#include <glm/vec3.hpp>

#include <cstdint>

// The wave field SEA_BASE::WaveXZ reads this frame (its heights; no wakes), for the GPU's other readers (the coast
// foam's strands): its texture and what sea_surface.sh needs to read it (sea_surface_gpu.hpp).
struct SeaHeightField
{
    int32_t texture = -1; // renderer texture id: the cascades' samples, RGBA16F, cascade c in rows c * size..
    int32_t size = 0;     // samples a side of each cascade
    int32_t cascades = 0;
    float patch[3]{};                    // metres each cascade repeats over
    float mean_level = 0.0f;             // the still water's height
    float lowest = 0.0f, highest = 0.0f; // bounds of the surface's height this frame
    glm::vec3 camera{};                  // beyond `reach` metres of it (in x, z) the sea is flat at mean_level
    float reach = 0.0f;
    float main_sampling[2][4]{}; // the main cascade's sampling registers for world positions (sea_surface_gpu.hpp)
};
