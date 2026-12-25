// The sea's pattern textures made at load for a game that ships none of its own. README.md, "Patterns".
#pragma once

#include <cstdint>
#include <vector>

namespace storm::sea
{
enum class SeaPattern
{
    Foam,     // the whitecaps' and the surf front's foam: bubbles crowding into rims, in patches
    Lace,     // the foam lace a breaking wave leaves: a thin network with holes
    Caustics, // the light the waves focus on what lies under them: a bright net of lines
};

// The pattern over a tile of size x size texels (a power of two, at least 8), repeating seamlessly, and every level of
// 2 x 2 averages down to one texel: levels[0] is the tile, each byte the pattern's value (0..1 as 0..255).
// Made on the first call and kept: the sea is created anew in every place, its patterns never change. One thread.
const std::vector<std::vector<uint8_t>> &MakeSeaPattern(SeaPattern kind, int size);
} // namespace storm::sea
