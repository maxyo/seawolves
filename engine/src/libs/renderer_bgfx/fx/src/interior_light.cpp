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
    // The window clipped to the surface's hemisphere, then the clamped cosine over that spherical polygon.
    std::array<glm::vec3, 6> polygon;
    int count = 0;
    glm::vec3 previous = window.corners[3] - p;
    float previous_height = glm::dot(previous, n);
    for (const glm::vec3 &corner : window.corners)
    {
        const glm::vec3 current = corner - p;
        const float height = glm::dot(current, n);
        if ((previous_height > 0.0f) != (height > 0.0f))
            polygon[size_t(count++)] = glm::mix(previous, current, previous_height / (previous_height - height));
        if (height > 0.0f)
            polygon[size_t(count++)] = current;
        previous = current;
        previous_height = height;
    }
    if (count < 3)
        return 0.0f;
    glm::vec3 a = glm::normalize(polygon[size_t(count - 1)]);
    float integral = 0.0f;
    for (int i = 0; i < count; ++i)
    {
        const glm::vec3 b = glm::normalize(polygon[size_t(i)]);
        const glm::vec3 axis = glm::cross(a, b);
        const float sine = glm::length(axis);
        integral -= glm::dot(axis, n) * std::atan2(sine, glm::dot(a, b)) / std::max(sine, 1e-7f);
        a = b;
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
