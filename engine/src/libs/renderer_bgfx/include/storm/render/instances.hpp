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

// Impostor: one camera-facing quad per instance, the quad's picture taken from an atlas of views around the object.
// Records of two vectors: (foot x, y, z in the world, height scale), (the object's x axis in xz, its z axis in xz:
// lengths = its horizontal scale). The draw's vertices are the quad's corners in a_position.xy (0..1).
inline constexpr size_t kImpostorViews = 8; // view k looks at the object from the azimuth k·45° (atan2(z, x))
struct ImpostorViews
{
    // Per view, in the object's units: the quad's horizontal range along cross(up, towards the viewer) and its
    // vertical range (x0, x1, y0, y1), and the atlas coordinates at those edges (u at x0, u at x1, v at y0, v at y1).
    std::array<glm::vec4, kImpostorViews> extent{}, uv{};
    // Distance to the camera where the trees fade out, and the length of the fade (metres).
    float fade_end = 0.f, fade_length = 1.f;
};

// The draws that follow are drawn once per record of `buffer` in [first, first + count), until reset (null).
struct EffectsInstances
{
    enum class Kind : uint8_t
    {
        Impostor,
    };
    Kind kind = Kind::Impostor;
    InstanceBuffer *buffer = nullptr;
    uint32_t first = 0, count = 0;
    // A sphere in the absolute world holding every instance's geometry: the lights are chosen for it.
    glm::vec3 center{};
    float radius = 0.f;
    const ImpostorViews *impostor = nullptr; // Kind::Impostor
};
void SetEffectsInstances(const EffectsInstances *instances);

} // namespace storm::render
