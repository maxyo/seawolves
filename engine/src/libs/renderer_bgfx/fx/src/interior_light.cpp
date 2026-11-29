#include "storm/fx/interior_light.hpp"

#include <algorithm>
#include <cmath>

namespace storm::fx
{

std::array<glm::vec3, 3> InteriorBoxAxes(glm::vec3 degrees)
{
    const glm::vec3 r = glm::radians(degrees);
    const float sx = std::sin(r.x), cx = std::cos(r.x), sy = std::sin(r.y), cy = std::cos(r.y), sz = std::sin(r.z),
                cz = std::cos(r.z);
    return {glm::vec3{sx * sy * sz + cz * cy, sz * cx, sx * cy * sz - cz * sy},
            glm::vec3{sx * sy * cz - sz * cy, cz * cx, sx * cy * cz + sz * sy}, glm::vec3{cx * sy, -sx, cx * cy}};
}

glm::vec3 InteriorBoxCoordinates(const InteriorLight &light, glm::vec3 p)
{
    const glm::vec3 d = p - light.center;
    return {glm::dot(light.axes[0], d) / light.size.x + 0.5f, glm::dot(light.axes[1], d) / light.size.y + 0.5f,
            glm::dot(light.axes[2], d) / light.size.z + 0.5f};
}

float InteriorCoverage(const InteriorLight &light, glm::vec3 p)
{
    const glm::vec3 box = InteriorBoxCoordinates(light, p);
    if (glm::any(glm::lessThan(box, glm::vec3(0.0f))) || glm::any(glm::greaterThan(box, glm::vec3(1.0f))))
        return 0.0f;
    const glm::vec3 depth = (0.5f - glm::abs(box - 0.5f)) * light.size;
    const float inside = std::min({depth.x, depth.y, depth.z});
    if (light.blend_distance <= 0.0f)
        return 1.0f;
    const float t = std::clamp(inside / light.blend_distance, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

std::vector<float> BuildInteriorLight(const InteriorLight &light, const std::array<float, 4> &shares)
{
    const size_t count = size_t(light.dims[0]) * light.dims[1] * light.dims[2];
    if (count == 0)
        return {};
    const glm::vec3 luma{0.2126f, 0.7152f, 0.0722f};
    // Saturation about the luminance is linear in the light, so it applies to the dc and the band alike.
    const auto saturate = [&](const glm::vec3 &c) {
        return glm::mix(glm::vec3(glm::dot(c, luma)), c, light.saturation) * light.strength;
    };
    std::vector<float> out(count * 4 * 4, 0.0f);
    bool any = false;
    for (size_t i = 0; i < count; ++i)
    {
        glm::vec3 dc{0.0f};
        std::array<glm::vec3, 3> l1{};
        float valid = 0.0f;
        for (size_t p = 0; p < 4; ++p)
        {
            if (shares[p] <= 0.0f || light.periods[p].size() != count)
                continue;
            any = true;
            const InteriorLight::Probe &probe = light.periods[p][i];
            if (!probe.valid)
                continue;
            dc += shares[p] * probe.dc;
            for (int b = 0; b < 3; ++b)
                l1[b] += shares[p] * probe.l1[b];
            valid += shares[p];
        }
        const glm::vec4 slab[4] = {glm::vec4(saturate(dc), valid),
                                   glm::vec4(saturate(l1[0]) * light.directionality, 0.0f),
                                   glm::vec4(saturate(l1[1]) * light.directionality, 0.0f),
                                   glm::vec4(saturate(l1[2]) * light.directionality, 0.0f)};
        for (size_t s = 0; s < 4; ++s)
            for (int c = 0; c < 4; ++c)
                out[(s * count + i) * 4 + c] = slab[s][c];
    }
    if (!any)
        return {};
    return out;
}

} // namespace storm::fx
