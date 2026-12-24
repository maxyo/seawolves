// Closing the open edges of an island's model at load (README.md): the land ends at the waterline, and pieces of it
// leave narrow slits between them; through both the sky shows behind the island. No engine dependencies but GLM.
#pragma once

#include "far_lod.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

namespace storm::geometry::open_edges
{

// An open edge (one triangle has it) whose triangle rises from it, with both corners at most kSkirtTop above the
// sea, gets a skirt straight down to kSkirtBottom. The game's islands end their land 0.5 m under to 0.5 m over the
// sea, their reefs and quays up to 3 m over it; near an island the game caps the waves at 6 m from trough to crest,
// so a trough is 3 m deep.
inline constexpr float kSkirtTop = 3.f;
inline constexpr float kSkirtBottom = -4.f;
// Two open edges facing each other (opposite directions, both corners of one within kSeamGap of the other) are
// joined: the islands' widest such slits are 0.55-0.84 m.
inline constexpr float kSeamGap = 1.f;
// ... when their pieces of the model are at least this wide seen from above: most open edges less than a metre apart
// are the leaves of palms and the boards of houses (pieces under 5 m), which would be tied together by strips.
inline constexpr float kSeamPiece = 10.f;

// Whether the model is an island's: in the islands folder (`model` as far_lod::InFolder takes it).
bool Wanted(std::string_view model);

// A model as its file lays it out: objects over vertex buffers (position at 0, normal at 12, colour at 24, then
// `uv_sets` pairs of floats from 28) and 16-bit triangles relative to each object's first vertex.
struct Buffer
{
    std::vector<uint8_t> vertices;
    uint32_t stride = 0;
    uint32_t uv_sets = 0;
};
struct Model
{
    std::vector<far_lod::MeshObject> objects;
    std::vector<Buffer> buffers;
    std::vector<uint16_t> triangles;
};

struct Result
{
    uint32_t skirted = 0, joined = 0;     // open edges given a skirt / joined to the edge facing them
    uint32_t vertices = 0, triangles = 0; // added
    uint32_t refused = 0;                 // edges left open: their object has no 16-bit index left
};

// Adds the skirts and joins to `model`: new vertices at the end of their buffer (each object's vertex range grows to
// reach them), new triangles after their object's own (later objects' first triangles move). A new vertex copies
// the edge's corner (normal, colour) and continues its triangle's texture coordinates. The layout must pass
// far_lod::CheckMeshLayout.
Result Close(Model &model);

} // namespace storm::geometry::open_edges
