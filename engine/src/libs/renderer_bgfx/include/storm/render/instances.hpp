// Draws repeated once per instance (renderer_bgfx README, "Instances"). Game thread only.
#pragma once

#include <storm_glm.h>

#include <array>
#include <cstdint>
#include <memory>
#include <span>

namespace storm::render
{

// The GPU copy of a list of instance records, `vec4s` four-float vectors each (the vertex shader's i_data0..). Kept
// on the CPU as well: the GPU copy is made again after the device is lost.
class InstanceBuffer;
inline constexpr uint32_t kMaxInstanceVec4s = 5; // the shaders' i_data0..i_data4
std::shared_ptr<InstanceBuffer> MakeInstanceBuffer(uint32_t vec4s);
// Replaces the whole list (a multiple of the record size).
void UpdateInstanceBuffer(InstanceBuffer &buffer, std::span<const glm::vec4> records);

// Mesh: records of three vectors, the rows of the object's transform (any affine one: tilted, mirrored, stretched).
// Impostor: records of two vectors: (foot x, y, z in the world, height scale), (the object's x axis in xz, its z axis
// in xz: lengths = its horizontal scale); it stands upright. One camera-facing quad per instance, the quad's picture
// taken from an atlas of views around the object; the draw's vertices are the quad's corners in a_position.xy (0..1).
inline constexpr size_t kImpostorViews = 8; // view k looks at the object from the azimuth k·45° (atan2(z, x))
struct ImpostorViews
{
    // Per view, in the object's units: the quad's horizontal range along cross(up, towards the viewer) and its
    // vertical range (x0, x1, y0, y1), and the atlas coordinates at those edges (u at x0, u at x1, v at y0, v at y1).
    std::array<glm::vec4, kImpostorViews> extent{}, uv{};
};
// The band of distances an instance is drawn in, with dithered cross-fades past its edges into the neighbouring bands
// (src/libs/foliage lods.hpp FadeCode): each edge is min(heights · the instance's height, cap) metres.
struct InstanceBand
{
    float near_heights = 0.f, far_heights = 0.f; // near 0: from the camera
    float near_cap = 0.f, far_cap = 0.f;
    float height = 0.f; // the object's height at scale 1
    float share = 0.1f; // the fades' length, a share of their edge's distance
};

// The draws that follow are drawn once per record of `buffer` in [first, first + count), until reset (null).
struct EffectsInstances
{
    enum class Kind : uint8_t
    {
        Impostor,
        Mesh, // the draw's vertices placed by each record
    };
    Kind kind = Kind::Impostor;
    InstanceBuffer *buffer = nullptr;
    uint32_t first = 0, count = 0;
    // A sphere in the absolute world holding every instance's geometry: the lights are chosen for it.
    glm::vec3 center{};
    float radius = 0.f;
    InstanceBand band;
    const ImpostorViews *impostor = nullptr; // Kind::Impostor
};
void SetEffectsInstances(const EffectsInstances *instances);

} // namespace storm::render
