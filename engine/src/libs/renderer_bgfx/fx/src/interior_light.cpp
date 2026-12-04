#include "storm/fx/interior_light.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <map>

#include <glm/gtc/constants.hpp>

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

glm::vec3 InteriorBoxCoordinates(const InteriorBox &box, glm::vec3 p)
{
    const glm::vec3 d = p - box.center;
    return {glm::dot(box.axes[0], d) / box.size.x + 0.5f, glm::dot(box.axes[1], d) / box.size.y + 0.5f,
            glm::dot(box.axes[2], d) / box.size.z + 0.5f};
}

float InteriorCoverage(const InteriorLight::Volume &volume, glm::vec3 p)
{
    const glm::vec3 box = InteriorBoxCoordinates(volume.box, p);
    if (glm::any(glm::lessThan(box, glm::vec3(0.0f))) || glm::any(glm::greaterThan(box, glm::vec3(1.0f))))
        return 0.0f;
    const glm::vec3 depth = (0.5f - glm::abs(box - 0.5f)) * volume.box.size;
    const float inside = std::min({depth.x, depth.y, depth.z});
    if (volume.blend_distance <= 0.0f)
        return 1.0f;
    const float t = std::clamp(inside / volume.blend_distance, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float InteriorExposureEv(const InteriorLight &light, glm::vec3 eye)
{
    float sum = 0.0f, weights = 0.0f, coverage = 0.0f;
    for (const InteriorLight::Volume &volume : light.volumes)
    {
        const float w = InteriorCoverage(volume, eye);
        sum += w * volume.exposure_ev;
        weights += w;
        coverage = std::max(coverage, w);
    }
    return weights > 0.0f ? sum / weights * coverage : 0.0f;
}

std::vector<float> BuildInteriorLight(const InteriorLight &light, const std::array<float, 4> &shares)
{
    const size_t count = size_t(light.dims[0]) * light.dims[1] * light.dims[2];
    int depths = -1; // the baked period with the largest share
    for (int p = 0; p < 4; ++p)
        if (shares[size_t(p)] > 0.0f && light.periods[size_t(p)].size() == count &&
            (depths < 0 || shares[size_t(p)] > shares[size_t(depths)]))
            depths = p;
    if (count == 0 || depths < 0)
        return {};
    const glm::vec3 luma{0.2126f, 0.7152f, 0.0722f};
    // Saturation about the luminance is linear in the light, so it applies to the dc and the band alike.
    const auto saturate = [&](const glm::vec3 &c) {
        return glm::mix(glm::vec3(glm::dot(c, luma)), c, light.saturation) * light.strength;
    };
    std::vector<float> out(count * kInteriorSlabs * 4, 0.0f);
    const auto put = [&](size_t slab, size_t i, const glm::vec4 &v) {
        for (int c = 0; c < 4; ++c)
            out[(slab * count + i) * 4 + c] = v[c];
    };
    for (size_t i = 0; i < count; ++i)
    {
        glm::vec3 dc{0.0f};
        std::array<glm::vec3, 3> l1{};
        float valid = 0.0f;
        for (size_t p = 0; p < 4; ++p)
        {
            if (shares[p] <= 0.0f || light.periods[p].size() != count || !light.periods[p][i].valid)
                continue;
            const InteriorLight::Probe &probe = light.periods[p][i];
            dc += shares[p] * probe.dc;
            for (int b = 0; b < 3; ++b)
                l1[b] += shares[p] * probe.l1[b];
            valid += shares[p];
        }
        const float mean = valid > 0.0f ? 1.0f / valid : 0.0f;
        put(0, i, glm::vec4(saturate(dc * mean), valid));
        for (size_t b = 0; b < 3; ++b)
            put(1 + b, i, glm::vec4(saturate(l1[b] * mean) * light.directionality, 0.0f));
        const std::array<float, 16> &d = light.periods[size_t(depths)][i].depth;
        for (size_t row = 0; row < 4; ++row)
            put(4 + row, i, glm::vec4(d[4 * row], d[4 * row + 1], d[4 * row + 2], d[4 * row + 3]));
    }
    return out;
}

namespace
{
glm::vec3 Middle(const InteriorLight::Window &w)
{
    return 0.25f * (w.corners[0] + w.corners[1] + w.corners[2] + w.corners[3]);
}

// Where the window's light ends: its farthest corner from its middle plus `reach`.
float Bound(const InteriorLight::Window &w, float reach)
{
    const glm::vec3 middle = Middle(w);
    float radius = 0.0f;
    for (const glm::vec3 &c : w.corners)
        radius = std::max(radius, glm::distance(c, middle));
    return radius + reach;
}
} // namespace

std::vector<InteriorLight::Window> InteriorWindows(std::span<const std::pair<std::string, glm::vec3>> locators,
                                                   std::span<const int> reversed, std::vector<std::string> &problems)
{
    struct Found
    {
        InteriorLight::Window window{};
        unsigned corners = 0;
    };
    std::map<int, Found> found;
    for (const auto &[name, position] : locators)
    {
        // ray_<number>_<corner>
        int number = 0, corner = -1;
        if (name.size() >= 7 && name.starts_with("ray_") && name[name.size() - 2] == '_')
        {
            const char *end = name.data() + name.size() - 2;
            const auto parsed = std::from_chars(name.data() + 4, end, number);
            if (parsed.ec == std::errc{} && parsed.ptr == end)
                corner = name.back() - '1';
        }
        if (corner < 0 || corner > 3 || (found[number].corners & (1u << corner)))
        {
            problems.push_back("good_rays locator " + name + " is not one corner of a window");
            continue;
        }
        found[number].window.corners[size_t(corner)] = position;
        found[number].corners |= 1u << corner;
    }
    std::vector<InteriorLight::Window> out;
    for (auto &[number, f] : found)
    {
        if (f.corners != 15u)
        {
            if (f.corners)
                problems.push_back("good_rays window " + std::to_string(number) + " needs corners 1, 2, 3 and 4");
            continue;
        }
        if (std::ranges::find(reversed, number) != reversed.end())
            std::swap(f.window.corners[1], f.window.corners[3]);
        out.push_back(f.window);
    }
    return out;
}

float WindowFormFactor(const InteriorLight::Window &window, float reach, glm::vec3 p, glm::vec3 n)
{
    const glm::vec3 inward =
        glm::normalize(glm::cross(window.corners[1] - window.corners[0], window.corners[2] - window.corners[0]));
    const glm::vec3 offset = p - Middle(window);
    const float bound = Bound(window, reach), distance = glm::length(offset);
    if (distance >= bound || glm::dot(offset, inward) <= 0.001f)
        return 0.0f;
    // As ffInteriorWindow: the quad cut to the part above the surface's tangent plane, then Lambert's polygon formula
    // edge by edge.
    std::array<glm::vec3, 5> kept;
    size_t count = 0;
    for (size_t k = 0; k < 4; ++k)
    {
        const glm::vec3 a = window.corners[k] - p, b = window.corners[(k + 1) % 4] - p;
        const float ha = glm::dot(a, n), hb = glm::dot(b, n);
        if (ha > 0.0f && count < kept.size())
            kept[count++] = glm::normalize(a);
        if ((ha > 0.0f) != (hb > 0.0f) && count < kept.size())
            kept[count++] = glm::normalize(a + (b - a) * (ha / (ha - hb)));
    }
    if (count < 3)
        return 0.0f;
    float integral = 0.0f;
    for (size_t k = 0; k < count; ++k)
    {
        const glm::vec3 a = kept[k], b = kept[(k + 1) % count];
        const glm::vec3 normal = glm::cross(a, b);
        const float sine = glm::length(normal);
        integral -= std::atan2(sine, glm::dot(a, b)) * glm::dot(normal, n) / std::max(sine, 1e-7f);
    }
    const float fade = 1.0f - glm::smoothstep(0.65f * bound, bound, distance);
    return glm::clamp(integral / glm::two_pi<float>(), 0.0f, 1.0f) * fade;
}

std::vector<std::array<float, 4>> PackInteriorWindows(const InteriorLight &light, glm::vec3 eye, float daylight,
                                                      glm::vec3 sky, int most)
{
    const float t = glm::clamp(daylight, 0.0f, 1.0f);
    const float intensity = glm::mix(light.window_night.intensity, light.window_day.intensity, t);
    const float reach = glm::mix(light.window_night.reach, light.window_day.reach, t);
    if (!(intensity > 0.0f) || light.windows.empty() || most <= 0)
        return {{0.0f, 0.0f, 0.0f, 0.0f}};
    // Nearest first by where each one's light begins for the eye (inside its reach: 0).
    std::vector<std::pair<float, size_t>> order;
    for (size_t i = 0; i < light.windows.size(); ++i)
        order.push_back(
            {std::max(glm::distance(eye, Middle(light.windows[i])) - Bound(light.windows[i], reach), 0.0f), i});
    std::ranges::stable_sort(order);
    order.resize(std::min(order.size(), size_t(most)));
    const glm::vec3 colour = glm::max(sky, 0.0f) / std::max({sky.r, sky.g, sky.b, 1e-4f}) * intensity;
    std::vector<std::array<float, 4>> rows{{colour.r, colour.g, colour.b, float(order.size())}};
    for (const auto &[distance, i] : order)
    {
        const InteriorLight::Window &w = light.windows[i];
        for (size_t c = 0; c < 4; ++c)
            rows.push_back({w.corners[c].x, w.corners[c].y, w.corners[c].z, c == 0 ? Bound(w, reach) : 0.0f});
    }
    return rows;
}

} // namespace storm::fx
