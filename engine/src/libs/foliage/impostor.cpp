#include "impostor.hpp"

#include <algorithm>
#include <cmath>

namespace storm::foliage
{

std::optional<Impostor> MakeImpostor(const Asset &asset, std::string &error)
{
    struct Plane
    {
        bool seen = false;
        glm::vec3 normal{};
        float x0 = INFINITY, x1 = -INFINITY, y0 = INFINITY, y1 = -INFINITY;
        glm::vec2 uv_x0{}, uv_x1{}, uv_y0{}, uv_y1{};
    };
    std::array<Plane, kViews> planes;
    Impostor impostor;
    bool found = false;
    for (const Mesh &mesh : asset.meshes)
    {
        if (mesh.lod != asset.billboard)
            continue;
        found = true;
        impostor.material = mesh.material;
        impostor.alpha_cutoff = asset.materials[mesh.material].alpha_cutoff;
        for (const MeshVertex &v : mesh.vertices)
        {
            const glm::vec3 normal(v.normal[0], v.normal[1], -v.normal[2]);
            if (std::abs(normal.y) > 0.5f)
                continue; // the view from above: not drawn
            const float azimuth = std::atan2(normal.z, normal.x) * (4.0f / glm::pi<float>());
            const float nearest = std::round(azimuth);
            if (std::abs(azimuth - nearest) > 0.06f) // within 2.7°
            {
                error = "has a billboard plane facing between the eight views";
                return std::nullopt;
            }
            Plane &plane = planes[static_cast<size_t>(nearest + 8) % kViews];
            const glm::vec3 position(v.position[0], v.position[1], -v.position[2]);
            const glm::vec3 across = glm::cross(glm::vec3(0, 1, 0), glm::normalize(glm::vec3(normal.x, 0, normal.z)));
            const float x = glm::dot(position, across);
            const glm::vec2 uv(v.uv[0], 1.0f - v.uv[1]);
            plane.seen = true;
            if (x < plane.x0)
                plane.x0 = x, plane.uv_x0 = uv;
            if (x > plane.x1)
                plane.x1 = x, plane.uv_x1 = uv;
            if (position.y < plane.y0)
                plane.y0 = position.y, plane.uv_y0 = uv;
            if (position.y > plane.y1)
                plane.y1 = position.y, plane.uv_y1 = uv;
        }
    }
    if (!found)
    {
        error = "has no billboard level";
        return std::nullopt;
    }
    for (size_t k = 0; k < kViews; ++k)
    {
        const Plane &p = planes[k];
        if (!p.seen || !(p.x1 > p.x0) || !(p.y1 > p.y0))
        {
            error = "has no billboard plane for the view at " + std::to_string(k * 45) + "°";
            return std::nullopt;
        }
        impostor.extent[k] = {p.x0, p.x1, p.y0, p.y1};
        impostor.uv[k] = {p.uv_x0.x, p.uv_x1.x, p.uv_y0.y, p.uv_y1.y};
        impostor.height = std::max(impostor.height, p.y1);
    }
    return impostor;
}

} // namespace storm::foliage
