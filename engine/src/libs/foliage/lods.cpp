#include "lods.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace storm::foliage
{

LodBands MakeLodBands(const Asset &asset, float projection_scale, float lod_scale, uint32_t first)
{
    LodBands bands;
    while (bands.first + 1 < asset.levels.size() && asset.levels[bands.first + 1].lod <= first)
        ++bands.first;
    for (size_t level = bands.first; level < asset.levels.size(); ++level)
    {
        const float until = asset.levels[level].until;
        bands.edges.push_back(until > 0.f ? projection_scale * lod_scale / (2.f * until) : INFINITY);
    }
    return bands;
}

float FadeCode(float distance, float near, float far, float share)
{
    const float in = near > 0.f ? std::clamp((distance - near) / (share * near), 0.f, 1.f) : 1.f;
    const float out = std::clamp((distance - far) / (share * far), 0.f, 1.f);
    return in < 1.f ? in : out > 0.f ? 2.f + out : 1.f;
}

bool FadeDraws(float code, float noise)
{
    return code < 1.5f ? noise < code : noise >= code - 2.f;
}

bool InBand(float distance, float near, float far, float share)
{
    return distance >= near && distance < far * (1.f + share) && far > near;
}

void ConvertMesh(const Mesh &mesh, std::vector<DrawVertex> &vertices, std::vector<uint16_t> &indices)
{
    // The attributes' floats (kChannelNames): st_anchor_xy, st_anchor_z_ao and st_geometry, in the source's z-up
    // frame: its (x, y, z) is the mesh's (x, z, -y), so the engine's (x, z, y) once z is negated like the positions.
    constexpr size_t kAnchorX = 4, kAnchorY = 5, kAnchorZ = 6, kKind = 33;
    vertices.resize(mesh.vertices.size());
    for (size_t i = 0; i < vertices.size(); ++i)
    {
        const MeshVertex &v = mesh.vertices[i];
        const float *a = mesh.attributes.data() + i * kAttributeChannels * 2;
        vertices[i] = {{v.position[0], v.position[1], -v.position[2]},
                       {v.normal[0], v.normal[1], -v.normal[2]},
                       {v.uv[0], 1.f - v.uv[1]},
                       {v.occlusion, 0.f},
                       {a[kAnchorX], a[kAnchorZ], a[kAnchorY], a[kKind]}};
    }
    indices.resize(mesh.indices.size());
    for (size_t t = 0; t + 2 < indices.size(); t += 3)
    {
        indices[t] = static_cast<uint16_t>(mesh.indices[t]);
        indices[t + 1] = static_cast<uint16_t>(mesh.indices[t + 2]);
        indices[t + 2] = static_cast<uint16_t>(mesh.indices[t + 1]);
    }
}

float UvDensity(const Mesh &mesh)
{
    std::vector<std::pair<float, float>> triangles; // density, area
    float whole = 0;
    for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
    {
        const MeshVertex &a = mesh.vertices[mesh.indices[t]], &b = mesh.vertices[mesh.indices[t + 1]],
                         &c = mesh.vertices[mesh.indices[t + 2]];
        const glm::vec3 p = glm::make_vec3(a.position);
        const float area = glm::length(glm::cross(glm::make_vec3(b.position) - p, glm::make_vec3(c.position) - p));
        const float uv_area =
            std::abs((b.uv[0] - a.uv[0]) * (c.uv[1] - a.uv[1]) - (b.uv[1] - a.uv[1]) * (c.uv[0] - a.uv[0]));
        if (area <= 0.f)
            continue;
        triangles.emplace_back(std::sqrt(uv_area / area), area);
        whole += area;
    }
    std::ranges::sort(triangles);
    float passed = 0;
    for (const auto &[density, area] : triangles)
        if ((passed += area) >= 0.1f * whole)
            return density;
    return 0.f;
}

uint32_t UnseenLevels(uint32_t width, uint32_t height, float uv_density, float pixels)
{
    uint32_t unseen = 0;
    for (float texels = std::sqrt(static_cast<float>(width) * static_cast<float>(height)) * uv_density;
         pixels > 0.f && texels >= 2.f * pixels; texels /= 2.f)
        ++unseen;
    return unseen;
}

} // namespace storm::foliage
