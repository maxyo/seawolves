// A painted ground's mesh (scene_data::TerrainPaint) made ready to be drawn in one call, and the roads cut into it.
// No engine dependencies: tests/painted_ground builds it alone.
#pragma once

#include <storm/render/painted_vertex.hpp>
#include <storm/scene_data/scene_data.hpp>

#include <storm_glm.h>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace storm::geometry::painted_ground
{

// The model's object as its file holds it: the vertex colour's bytes are the weights of its palette's slots.
struct Vertex
{
    glm::vec3 position, normal;
    std::array<uint8_t, 4> weights;
    glm::vec2 uv0, uv1;
};

struct Input
{
    std::span<const Vertex> vertices;
    std::span<const uint16_t> triangles; // three indices each
    const scene_data::PaintSurface *surface = nullptr;
    std::array<uint8_t, scene_data::kPaintSlots> layers{}; // a slot's layer in the maps' arrays, kNoLayer: unused
    std::span<const scene_data::RoadPath> roads;
    std::span<const uint8_t> road_materials; // of each road, 1..15
};
inline constexpr uint8_t kNoLayer = 0xFF;

struct Part // at most 65535 vertices
{
    std::vector<render::PaintedVertex> vertices;
    std::vector<uint16_t> triangles;
};
struct Ground
{
    std::string problem; // why the object cannot be painted; empty: painted
    std::vector<Part> parts;
    uint32_t road_triangles = 0; // of the parts' triangles, those a road covers
};

// Checks that the painting was made on this very mesh, then writes every corner with the slots of its whole triangle
// (corners of one triangle may lie in different palettes) and cuts the triangles along the roads' edges, seen from
// above: a road lies on the ground as its shading. An edge gets the points of both its sides, so nothing cracks.
Ground Paint(const Input &input);

// The digests the painting names its mesh and its weights by.
std::string Signature(std::span<const Vertex> vertices, std::span<const uint16_t> triangles);

} // namespace storm::geometry::painted_ground
