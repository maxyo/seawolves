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

InteriorLight::Settings InteriorSettings(const InteriorLight::Volume &volume, const std::array<float, 4> &shares)
{
    if (volume.static_lighting)
        return volume.periods[1];
    InteriorLight::Settings out{0.0f, 0.0f, glm::vec3(0.0f), 0.0f, 0.0f, 0.0f, 0.0f, glm::vec3(0.0f)};
    for (size_t p = 0; p < shares.size(); ++p)
    {
        const InteriorLight::Settings &s = volume.periods[p];
        out.diffuse += shares[p] * s.diffuse;
        out.tint_mix += shares[p] * s.tint_mix;
        out.tint += shares[p] * s.tint;
        out.exposure_ev += shares[p] * s.exposure_ev;
        out.strength += shares[p] * s.strength;
        out.saturation += shares[p] * s.saturation;
        out.directionality += shares[p] * s.directionality;
        out.window_tint += shares[p] * s.window_tint;
    }
    return out;
}

float InteriorExposureEv(const InteriorLight &light, const std::array<float, 4> &shares, glm::vec3 eye)
{
    float sum = 0.0f, weights = 0.0f, coverage = 0.0f;
    for (const InteriorLight::Volume &volume : light.volumes)
    {
        const float w = InteriorCoverage(volume, eye);
        sum += w * InteriorSettings(volume, shares).exposure_ev;
        weights += w;
        coverage = std::max(coverage, w);
    }
    return weights > 0.0f ? sum / weights * coverage : 0.0f;
}

namespace
{
size_t Count(const std::array<int, 3> &dims)
{
    return size_t(dims[0]) * size_t(dims[1]) * size_t(dims[2]);
}

// The bin of the octahedral square the direction falls in (ffOctahedral of ff_interior.sh).
size_t DepthBin(const glm::vec3 &d)
{
    glm::vec2 uv = glm::vec2(d) / std::max(std::abs(d.x) + std::abs(d.y) + std::abs(d.z), 1e-8f);
    if (d.z < 0.0f)
        uv = {(1.0f - std::abs(uv.y)) * (uv.x < 0.0f ? -1.0f : 1.0f),
              (1.0f - std::abs(uv.x)) * (uv.y < 0.0f ? -1.0f : 1.0f)};
    const glm::ivec2 bin = glm::clamp(glm::ivec2((uv * 0.5f + 0.5f) * 4.0f), 0, 3);
    return size_t(bin.x + 4 * bin.y);
}

// The probes of `bake` around the probe (x, y, z) of the lattice `dims` over the same box, and their weights: trilinear
// among the valid ones, those a wall hides from it at a twentieth (all of them hidden: their plain mean).
struct Around
{
    std::array<size_t, 8> probe{};
    std::array<float, 8> weight{};
    float total = 0.0f;
};
Around ProbesAround(const InteriorBox &box, const InteriorBake &bake, const std::array<int, 3> &dims,
                    const glm::ivec3 &cell)
{
    const glm::vec3 from(float(bake.dims[0]), float(bake.dims[1]), float(bake.dims[2]));
    const glm::vec3 unit = (glm::vec3(cell) + 0.5f) / glm::vec3(float(dims[0]), float(dims[1]), float(dims[2]));
    const glm::vec3 at = glm::clamp(unit * from - 0.5f, glm::vec3(0.0f), from - 1.0f);
    const glm::vec3 base = glm::floor(at), f = at - base;
    Around out;
    for (int corner = 0; corner < 8; ++corner)
    {
        const glm::vec3 side(float(corner & 1), float((corner >> 1) & 1), float(corner >> 2));
        const glm::vec3 part = glm::mix(1.0f - f, f, side);
        const glm::vec3 c = glm::min(base + side, from - 1.0f);
        const size_t i = size_t(c.x) + size_t(bake.dims[0]) * (size_t(c.y) + size_t(bake.dims[1]) * size_t(c.z));
        const InteriorLight::Probe &probe = bake.probes[i];
        float w = probe.valid ? part.x * part.y * part.z : 0.0f;
        const glm::vec3 inside = (unit - (c + 0.5f) / from) * box.size;
        const glm::vec3 way = inside.x * box.axes[0] + inside.y * box.axes[1] + inside.z * box.axes[2];
        if (glm::length(way) > probe.depth[DepthBin(way)] + 0.05f)
            w *= 0.05f;
        out.probe[size_t(corner)] = i;
        out.weight[size_t(corner)] = w;
        out.total += w;
    }
    return out;
}
} // namespace

InteriorLight::Grid InteriorGrid(const InteriorBox &box, std::array<InteriorBake, 4> bakes, int windows,
                                 std::vector<uint8_t> sight, int sight_period)
{
    InteriorLight::Grid out;
    out.box = box;
    const InteriorBake *densest = nullptr;
    for (const InteriorBake &bake : bakes)
        if (!bake.probes.empty() && (!densest || Count(bake.dims) > Count(densest->dims)))
            densest = &bake;
    if (!densest)
        return out;
    out.dims = densest->dims;
    const auto each_cell = [&](const auto &visit) {
        size_t i = 0;
        for (int z = 0; z < out.dims[2]; ++z)
            for (int y = 0; y < out.dims[1]; ++y)
                for (int x = 0; x < out.dims[0]; ++x)
                    visit(i++, glm::ivec3(x, y, z));
    };
    if (windows > 0)
    {
        const InteriorBake &from = bakes[size_t(sight_period)];
        out.windows = windows;
        if (from.dims == out.dims)
            out.sight = std::move(sight);
        else
        {
            out.sight.assign(out.count() * size_t(windows), 255);
            each_cell([&](size_t i, const glm::ivec3 &cell) {
                const Around near = ProbesAround(box, from, out.dims, cell);
                for (size_t w = 0; w < size_t(windows) && near.total > 0.0f; ++w)
                {
                    float seen = 0.0f;
                    for (size_t k = 0; k < 8; ++k)
                        seen += near.weight[k] * float(sight[near.probe[k] * size_t(windows) + w]);
                    out.sight[i * size_t(windows) + w] = uint8_t(std::lround(seen / near.total));
                }
            });
        }
    }
    for (size_t p = 0; p < bakes.size(); ++p)
    {
        if (bakes[p].probes.empty() || bakes[p].dims == out.dims)
            continue;
        std::vector<InteriorLight::Probe> &probes = out.periods[p];
        probes = densest->probes;
        each_cell([&](size_t i, const glm::ivec3 &cell) {
            const Around near = ProbesAround(box, bakes[p], out.dims, cell);
            InteriorLight::Probe &probe = probes[i];
            probe.dc = glm::vec3(0.0f);
            probe.l1 = {};
            probe.valid = probe.valid && near.total > 0.0f;
            for (size_t k = 0; k < 8 && probe.valid; ++k)
            {
                const InteriorLight::Probe &source = bakes[p].probes[near.probe[k]];
                const float w = near.weight[k] / near.total;
                probe.dc += w * source.dc;
                for (size_t b = 0; b < 3; ++b)
                    probe.l1[b] += w * source.l1[b];
            }
        });
    }
    // The bakes on the lattice as they are, last: the others read the densest above.
    for (size_t p = 0; p < bakes.size(); ++p)
        if (!bakes[p].probes.empty() && bakes[p].dims == out.dims)
            out.periods[p] = std::move(bakes[p].probes);
    return out;
}

int InteriorSlabs(const InteriorLight::Grid &grid)
{
    return kInteriorSlabs + (grid.windows + 3) / 4;
}

std::vector<float> BuildInteriorLight(const InteriorLight::Volume &volume, const std::array<float, 4> &hour)
{
    const InteriorLight::Grid &grid = volume.grid;
    const std::array<float, 4> shares = volume.static_lighting ? std::array<float, 4>{0.0f, 1.0f, 0.0f, 0.0f} : hour;
    const size_t count = grid.count();
    int depths = -1; // the baked period with the largest share
    for (int p = 0; p < 4; ++p)
        if (shares[size_t(p)] > 0.0f && grid.periods[size_t(p)].size() == count &&
            (depths < 0 || shares[size_t(p)] > shares[size_t(depths)]))
            depths = p;
    if (count == 0 || depths < 0)
        return {};
    const InteriorLight::Settings settings = InteriorSettings(volume, hour);
    const glm::vec3 luma{0.2126f, 0.7152f, 0.0722f};
    // Saturation about the luminance is linear in the light, so it applies to the dc and the band alike.
    const auto saturate = [&](const glm::vec3 &c) {
        return glm::mix(glm::vec3(glm::dot(c, luma)), c, settings.saturation) * settings.strength;
    };
    std::vector<float> out(count * size_t(InteriorSlabs(grid)) * 4, 0.0f);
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
            if (shares[p] <= 0.0f || grid.periods[p].size() != count || !grid.periods[p][i].valid)
                continue;
            const InteriorLight::Probe &probe = grid.periods[p][i];
            dc += shares[p] * probe.dc;
            for (int b = 0; b < 3; ++b)
                l1[b] += shares[p] * probe.l1[b];
            valid += shares[p];
        }
        const float mean = valid > 0.0f ? 1.0f / valid : 0.0f;
        put(0, i, glm::vec4(saturate(dc * mean), valid));
        for (size_t b = 0; b < 3; ++b)
            put(1 + b, i, glm::vec4(saturate(l1[b] * mean) * settings.directionality, 0.0f));
        const std::array<float, 16> &d = grid.periods[size_t(depths)][i].depth;
        for (size_t row = 0; row < 4; ++row)
            put(4 + row, i, glm::vec4(d[4 * row], d[4 * row + 1], d[4 * row + 2], d[4 * row + 3]));
        for (size_t w = 0; w < size_t(grid.windows); ++w)
            out[((size_t(kInteriorSlabs) + w / 4) * count + i) * 4 + w % 4] =
                valid * (1.0f - float(grid.sight[i * size_t(grid.windows) + w]) / 255.0f);
    }
    return out;
}

InteriorTexels BuildInteriorTexels(const InteriorLight &light, const std::array<float, 4> &shares)
{
    InteriorTexels out;
    std::vector<std::vector<float>> parts;
    for (const InteriorLight::Volume &volume : light.volumes)
    {
        parts.push_back(BuildInteriorLight(volume, shares));
        out.first.push_back(parts.back().empty() ? -1 : out.size[2]);
        if (parts.back().empty())
            continue;
        out.size = {std::max(out.size[0], volume.grid.dims[0]), std::max(out.size[1], volume.grid.dims[1]),
                    out.size[2] + InteriorSlabs(volume.grid) * volume.grid.dims[2]};
    }
    out.rgba.assign(Count(out.size) * 4, 0.0f);
    for (size_t v = 0; v < parts.size(); ++v)
    {
        if (parts[v].empty())
            continue;
        const std::array<int, 3> &dims = light.volumes[v].grid.dims;
        const size_t row = size_t(dims[0]) * 4, rows = parts[v].size() / row;
        for (size_t r = 0; r < rows; ++r)
        {
            const size_t z = size_t(out.first[v]) + r / size_t(dims[1]), y = r % size_t(dims[1]);
            std::copy_n(parts[v].begin() + std::ptrdiff_t(r * row), row,
                        out.rgba.begin() + std::ptrdiff_t((z * size_t(out.size[1]) + y) * size_t(out.size[0]) * 4));
        }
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

// Whether four corners are a window: a flat quad whose every corner turns the same way.
bool FlatConvex(const std::array<glm::vec3, 4> &corners)
{
    float longest = 0.0f;
    for (size_t k = 0; k < 4; ++k)
        longest = std::max(longest, glm::distance(corners[k], corners[(k + 1) % 4]));
    const glm::vec3 across = glm::cross(corners[1] - corners[0], corners[2] - corners[0]);
    const float smallest = 1e-5f * longest * longest; // the least area of a corner's turn
    // Negated, so that a corner that is no number fails too.
    if (!(longest >= 0.001f && glm::length(across) >= smallest))
        return false;
    const glm::vec3 normal = glm::normalize(across);
    if (!(std::abs(glm::dot(corners[3] - corners[0], normal)) <= std::max(0.001f, 0.001f * longest)))
        return false;
    for (size_t k = 0; k < 4; ++k)
    {
        const glm::vec3 a = corners[(k + 1) % 4] - corners[k], b = corners[(k + 2) % 4] - corners[(k + 1) % 4];
        if (!(glm::dot(glm::cross(a, b), normal) > smallest))
            return false;
    }
    return true;
}
} // namespace

InteriorWindowSet InteriorWindows(std::span<const std::pair<std::string, glm::vec3>> locators,
                                  std::span<const int> reversed)
{
    struct Found
    {
        InteriorLight::Window window{};
        unsigned corners = 0;
        bool twice = false; // a corner is given twice
    };
    std::map<int, Found> found;
    InteriorWindowSet out;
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
        if (corner < 0 || corner > 3 || number <= 0)
        {
            out.strays.push_back("good_rays locator " + name + " is not a corner of a window");
            continue;
        }
        Found &f = found[number];
        f.twice = f.twice || (f.corners & (1u << corner)) != 0;
        f.window.corners[size_t(corner)] = position;
        f.corners |= 1u << corner;
    }
    for (auto &[number, f] : found)
    {
        const char *fault = f.twice                         ? " has a corner twice"
                            : f.corners != 15u              ? " needs corners 1, 2, 3 and 4"
                            : !FlatConvex(f.window.corners) ? " is not a flat convex quad"
                                                            : nullptr;
        if (fault)
        {
            out.left_out.push_back("good_rays window " + std::to_string(number) + fault);
            continue;
        }
        if (std::ranges::find(reversed, number) != reversed.end())
            std::swap(f.window.corners[1], f.window.corners[3]);
        out.windows.push_back(f.window);
    }
    return out;
}

bool WindowsAsBaked(size_t windows, std::span<const int> baked)
{
    const auto counts = [](int count) { return count > 0; };
    return std::ranges::any_of(baked, counts) &&
           std::ranges::all_of(baked, [&](int count) { return !counts(count) || size_t(count) == windows; });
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
    const glm::vec3 colour = glm::max(sky, 0.0f) / std::max({sky.r, sky.g, sky.b, 1e-4f});
    std::vector<std::array<float, 4>> rows{{colour.r, colour.g, colour.b, intensity}};
    for (const auto &[distance, i] : order)
    {
        const InteriorLight::Window &w = light.windows[i];
        for (size_t c = 0; c < 4; ++c)
            rows.push_back({w.corners[c].x, w.corners[c].y, w.corners[c].z,
                            c == 0   ? Bound(w, reach)
                            : c == 1 ? float(i)
                                     : 0.0f});
    }
    return rows;
}

namespace
{
constexpr float kSkyShare = 0.4f;   // the light of a window the sun does not stand before
constexpr float kSkyFall = 0.55f;   // how steeply its beam falls: metres down a metre into the room
constexpr float kLeastFace = 0.08f; // the sun begins to shine in at this cosine to the window, and is full
constexpr float kFullFace = 0.35f;  // from this one on
} // namespace

std::optional<WindowRay> MakeWindowRay(const InteriorLight::Window &window, const glm::vec3 &to_light, float sun,
                                       float daylight)
{
    const std::array<glm::vec3, 4> &c = window.corners;
    const glm::vec3 a = 0.5f * (c[1] - c[0] + c[2] - c[3]), b = 0.5f * (c[3] - c[0] + c[2] - c[1]);
    const glm::vec3 across = glm::cross(a, b);
    if (daylight <= 0.0f || glm::length(across) < 1e-4f)
        return std::nullopt;
    const glm::vec3 inward = glm::normalize(across);
    const float shines = sun * glm::smoothstep(kLeastFace, kFullFace, glm::dot(-to_light, inward));
    const glm::vec3 sky = glm::normalize(inward - glm::vec3(0.0f, kSkyFall, 0.0f));
    const glm::vec3 way = kWindowRayLength * glm::normalize(glm::mix(sky, -to_light, shines));
    const glm::vec3 from = 0.25f * (c[0] + c[1] + c[2] + c[3]) - 0.5f * (a + b);
    const glm::mat3 inverse = glm::inverse(glm::mat3(a, b, way));
    WindowRay ray;
    for (int i = 0; i < 3; ++i)
    {
        const glm::vec3 row(inverse[0][i], inverse[1][i], inverse[2][i]);
        ray.rows[i] = glm::vec4(row, -glm::dot(row, from));
    }
    for (int i = 0; i < 8; ++i)
        ray.corners[i] =
            from + (i & 1 ? a : glm::vec3(0.0f)) + (i & 2 ? b : glm::vec3(0.0f)) + (i & 4 ? way : glm::vec3(0.0f));
    ray.light = std::min(daylight, 1.0f) * glm::mix(kSkyShare, 1.0f, shines);
    return ray;
}

float WindowRayAt(const WindowRay &ray, const glm::vec3 &p)
{
    const glm::vec4 at(p, 1.0f);
    const glm::vec3 q(glm::dot(ray.rows[0], at), glm::dot(ray.rows[1], at), glm::dot(ray.rows[2], at));
    if (glm::any(glm::lessThan(q, glm::vec3(0.0f))) || glm::any(glm::greaterThan(q, glm::vec3(1.0f))))
        return 0.0f;
    const glm::vec2 side =
        glm::smoothstep(glm::vec2(0.0f), glm::vec2(0.25f), glm::min(glm::vec2(q), 1.0f - glm::vec2(q)));
    return ray.light * side.x * side.y * (1.0f - q.z) * (1.0f - q.z);
}

} // namespace storm::fx
