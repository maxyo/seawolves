// How much GPU memory a place's textures may take, and which of them give up their largest levels when they do not fit.
// Design: renderer_bgfx/README.md, "A place's texture memory".
#pragma once

#include <algorithm>
#include <cstdint>
#include <queue>
#include <span>
#include <tuple>
#include <vector>

namespace storm::texture
{
// An eighth of the device's memory, 1.4 GB on a phone with 12 GB: the system and the other apps leave a game about a
// third, and its scripts, models, targets and the loading itself take the rest of that.
inline uint64_t place_texture_budget(uint64_t physical_memory)
{
    return physical_memory / 8;
}

struct PlaceTexture
{
    uint64_t bytes = 0;    // on the GPU with all its levels
    uint32_t max_cut = 0;  // the levels it can lose
    bool material = false; // numbers, not colour (a normal or roughness map): among equals it is cut first
};

// The levels each texture loses so that all of them fit in `budget`: the largest one loses its top level (a quarter
// stays) until they do. None where they fit; as many as there are where they cannot.
inline std::vector<uint32_t> fit_textures(std::span<const PlaceTexture> textures, uint64_t budget)
{
    std::vector<uint32_t> cut(textures.size(), 0);
    uint64_t total = 0;
    using Entry =
        std::tuple<uint64_t, bool, size_t>; // bytes now, material, the place in the list (the last goes first)
    std::priority_queue<Entry> largest;
    for (size_t i = 0; i < textures.size(); ++i)
    {
        total += textures[i].bytes;
        if (textures[i].max_cut)
            largest.emplace(textures[i].bytes, textures[i].material, i);
    }
    while (total > budget && !largest.empty())
    {
        const auto [bytes, material, i] = largest.top();
        largest.pop();
        const uint64_t left = bytes / 4;
        total -= bytes - left;
        if (++cut[i] < textures[i].max_cut)
            largest.emplace(left, material, i);
    }
    return cut;
}
} // namespace storm::texture
