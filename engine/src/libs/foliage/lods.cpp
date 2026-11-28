#include "lods.hpp"

#include <algorithm>

namespace storm::foliage
{

LodBands MakeLodBands(const Asset &asset, float projection_scale, float lod_scale, uint32_t first)
{
    LodBands bands;
    const uint32_t last = asset.lods - 2;
    bands.first = std::min(first, last);
    for (uint32_t level = bands.first; level <= last; ++level)
        bands.edges.push_back(projection_scale * lod_scale / (2.f * asset.lod_screen_heights[level]));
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
    vertices.resize(mesh.vertices.size());
    for (size_t i = 0; i < vertices.size(); ++i)
    {
        const MeshVertex &v = mesh.vertices[i];
        vertices[i] = {{v.position[0], v.position[1], -v.position[2]},
                       {v.normal[0], v.normal[1], -v.normal[2]},
                       {v.uv[0], 1.f - v.uv[1]},
                       {v.occlusion, 0.f}};
    }
    indices.resize(mesh.indices.size());
    for (size_t t = 0; t + 2 < indices.size(); t += 3)
    {
        indices[t] = static_cast<uint16_t>(mesh.indices[t]);
        indices[t + 1] = static_cast<uint16_t>(mesh.indices[t + 2]);
        indices[t + 2] = static_cast<uint16_t>(mesh.indices[t + 1]);
    }
}

} // namespace storm::foliage
