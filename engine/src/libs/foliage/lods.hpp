// A tree's mesh levels near the camera and the cross-fades between them and into its impostor (README.md, "Levels").
#pragma once

#include "foliage_files.hpp"

#include <glm/glm.hpp>

#include <array>
#include <vector>

namespace storm::foliage
{

// The levels drawn as meshes, Asset::levels[first] to the last, each until its far edge: edges[i] is where
// levels[first + i] gives way, in heights of the tree (the last gives way to the impostor, or never: infinite).
struct LodBands
{
    size_t first = 0;
    std::vector<float> edges;
};
// The level changes where the tree takes the level's share of the screen's height (MeshLevel::until), times
// `lod_scale` (above 1: finer levels farther), from the level due at the number `first` on. `projection_scale`: the
// projection's vertical scale, 1 / tan(half the field of view).
LodBands MakeLodBands(const Asset &asset, float projection_scale, float lod_scale, uint32_t first);

// A level drawn from `near` to `far` (metres; near 0: from the camera) fades in past its near edge and out past its far
// edge over `share` of the edge's distance; the next level fades in over the same stretch, so a pixel is drawn by
// exactly one of the two. The code: 0..1 fading in (a pixel is drawn where its noise in 0..1 is below it), 2..3
// fading out (drawn where the noise is at least the code - 2). The shaders compute the same (ff_instances.sh).
float FadeCode(float distance, float near, float far, float share);
bool FadeDraws(float code, float noise);
// Whether a tree at `distance` is drawn at all in that band.
bool InBand(float distance, float near, float far, float share);

// A mesh level's vertices for the engine's frame: z negated (the asset is right-handed), the winding reversed with
// it, v down; 16-bit indices (every mesh of the format has fewer than 65 536 vertices). The second texture
// coordinates' u is the vertex's ambient occlusion (EffectsSurfaceMaterial::vertex_occlusion); the third carry its leaf
// card's anchor in the same frame and its geometry kind (0 bark, 3 a frond, 4 a leaf: render::EffectsSway::Foliage).
struct DrawVertex
{
    float position[3], normal[3], uv[2], occlusion[2], anchor[4];
};
static_assert(sizeof(DrawVertex) == 56);
void ConvertMesh(const Mesh &mesh, std::vector<DrawVertex> &vertices, std::vector<uint16_t> &indices);

// How dense texture coordinates lie on a triangle, their units per metre, and its weight by its area.
struct UvTriangle
{
    float density = 0.f, area = 0.f;
};
UvTriangle MakeUvTriangle(const std::array<glm::vec3, 3> &corners, const std::array<glm::vec2, 3> &uv);
// The density of a surface of such triangles: a tenth of it lies looser. 0 for one without an area.
float UvDensity(std::vector<UvTriangle> triangles);
float UvDensity(const Mesh &mesh);
// What a metre a metre away takes of a screen of 1080 lines with the locations' camera (its vertical scale 2.375).
inline constexpr float kPixelsPerMetre = 1283.f;
// The top mip levels of a texture of width × height that nobody sees at `uv_density` where a metre never takes more
// than `pixels` of the screen: the first level kept is the coarsest that still has a texel for each of them.
uint32_t UnseenLevels(uint32_t width, uint32_t height, float uv_density, float pixels);

} // namespace storm::foliage
