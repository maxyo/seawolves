#include "ocean_shore.hpp"

#include "ocean_field.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace storm::sea::ocean
{
namespace
{
constexpr float kTwoPi = 2.0f * std::numbers::pi_v<float>;
// The breaking waves' slow variation: two sets of crests across the band (that engine's surf_wave).
constexpr glm::vec2 kLongSet{0.109f, 0.063f}, kShortSet{-0.072f, 0.185f};

float Smoothstep(float e0, float e1, float x)
{
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
float Cross(glm::vec2 a, glm::vec2 b)
{
    return a.x * b.y - a.y * b.x;
}

// One segment of a stroke, as that engine's shore field reads it (positions from the grid's centre).
struct Segment
{
    glm::vec2 p0, p1, n0, n1;            // endpoints, the band's seaward directions there
    float w0 = 0.0f, w1 = 0.0f;          // band widths there
    float strength = 0.0f, along = 0.0f; // the stroke's strength, metres of the stroke before p0
    float length = 0.0f;                 // the open stroke's length (0 closed): its ends fade
    float calm = 0.0f;                   // metres of calm water behind the line (0: none)
    float mode = 0.0f, end_cap = 0.0f;   // >= 2: bands between the directed edges; 1 / end_cap: open ends cut
};

// At shoreline parameter t the band's cross-section joins the points on the two painted edges (that engine's
// sampleBand): solves cross(world - shore(t), ray(t)) = 0 for the nearest root within the band.
bool SampleBand(const Segment &s, glm::vec2 world, glm::vec2 first, glm::vec2 last, float lead, float tail,
                float fixed_reach, float &t, float &travel, float &width, glm::vec2 &seaward)
{
    const glm::vec2 edge = s.p1 - s.p0, p = world - s.p0, delta = last - first;
    const float a = -Cross(edge, delta);
    const float b = Cross(p, delta) - Cross(edge, first);
    const float c = Cross(p, first);
    const float epsilon = 1e-6f * std::max(1.0f, glm::length(edge) * std::max(glm::length(first), glm::length(last)));
    float roots[2]{};
    int count = 1;
    if (std::abs(a) <= epsilon)
    {
        if (std::abs(b) <= epsilon)
            return false;
        roots[0] = -c / b;
    }
    else
    {
        const float discriminant = b * b - 4.0f * a * c;
        if (discriminant < 0.0f)
            return false;
        const float q = -0.5f * (b + (b < 0.0f ? -1.0f : 1.0f) * std::sqrt(discriminant));
        if (q == 0.0f)
            roots[0] = -b / (2.0f * a);
        else
        {
            roots[0] = q / a;
            roots[1] = c / q;
            count = 2;
        }
    }
    float nearest = 1e30f;
    for (int i = 0; i < count; ++i)
    {
        if (roots[i] < -0.00001f || roots[i] > 1.00001f)
            continue;
        const float u = std::clamp(roots[i], 0.0f, 1.0f);
        const glm::vec2 ray = glm::mix(first, last, u);
        const float span = glm::length(ray);
        if (span < 0.001f)
            continue;
        const glm::vec2 direction = ray / span;
        const float metres = glm::dot(p - u * edge, direction);
        if (metres <= -lead || metres >= (fixed_reach > 0.0f ? fixed_reach : span) + tail ||
            std::abs(metres) >= nearest)
            continue;
        nearest = std::abs(metres);
        t = u;
        travel = metres;
        width = span;
        seaward = direction;
    }
    return nearest < 1e30f;
}

// A stroke's points' seaward directions: the painted direction, or the mean of the two edges' left normals.
std::vector<glm::vec2> PointDirections(const scene_data::SurfStroke &stroke)
{
    const size_t n = stroke.points.size();
    const auto edge_normal = [&](size_t i) {
        const scene_data::SurfPoint &a = stroke.points[i], &b = stroke.points[(i + 1) % n];
        const glm::vec2 e(b.x - a.x, b.z - a.z);
        const float l = glm::length(e);
        return l > 0.0f ? glm::vec2(-e.y, e.x) / l : glm::vec2(0.0f);
    };
    std::vector<glm::vec2> out(n);
    for (size_t i = 0; i < n; ++i)
    {
        const scene_data::SurfPoint &p = stroke.points[i];
        glm::vec2 d(0.0f);
        if (p.direction)
            d = glm::vec2((*p.direction)[0], (*p.direction)[1]);
        else
        {
            const bool first = i == 0 && !stroke.closed, last = i + 1 == n && !stroke.closed;
            if (!last)
                d += edge_normal(i);
            if (!first)
                d += edge_normal((i + n - 1) % n);
            const float l = glm::length(d);
            d = l > 0.0f ? d / l : d;
        }
        out[i] = stroke.flip ? -d : d;
    }
    return out;
}

std::vector<Segment> Segments(const scene_data::SurfMap &surf, glm::dvec2 &center, float &size)
{
    std::vector<Segment> out;
    glm::vec2 low(std::numeric_limits<float>::max()), high(std::numeric_limits<float>::lowest());
    const auto grow = [&](glm::vec2 p) {
        low = glm::min(low, p);
        high = glm::max(high, p);
    };
    for (const scene_data::SurfStroke &stroke : surf.strokes)
    {
        const float calm = stroke.suppress_waves ? stroke.suppression_distance : 0.0f;
        const size_t n = stroke.points.size();
        if (n < 2 || (stroke.strength <= 0.0f && calm <= 0.0f))
            continue;
        const std::vector<glm::vec2> directions = PointDirections(stroke);
        const size_t first = out.size();
        const size_t count = stroke.closed ? n : n - 1;
        float along = 0.0f;
        for (size_t i = 0; i < count; ++i)
        {
            const size_t j = (i + 1) % n;
            const scene_data::SurfPoint &a = stroke.points[i], &b = stroke.points[j];
            Segment s;
            s.p0 = {a.x, a.z};
            s.p1 = {b.x, b.z};
            const float length = glm::distance(s.p0, s.p1);
            if (length < 0.01f)
                continue;
            s.n0 = directions[i];
            s.n1 = directions[j];
            s.w0 = a.width;
            s.w1 = b.width;
            s.strength = stroke.strength;
            s.along = along;
            s.calm = calm;
            s.mode = ((a.direction || b.direction) ? 2.0f : 0.0f) + (!stroke.closed && i == 0 ? 1.0f : 0.0f);
            s.end_cap = !stroke.closed && i + 1 == count ? 1.0f : 0.0f;
            along += length;
            for (const glm::vec2 p : {s.p0, s.p1})
            {
                grow(p);
                grow(p + s.n0 * std::max(s.w0, s.w1));
                grow(p + s.n1 * std::max(s.w0, s.w1));
                grow(p - s.n0 * calm);
                grow(p - s.n1 * calm);
            }
            out.push_back(s);
        }
        for (size_t i = first; i < out.size(); ++i)
            out[i].length = stroke.closed ? 0.0f : along;
    }
    if (out.empty())
        return out;
    // That engine's grid: the bounds' centre, the longer side and 2.5 % more.
    center = glm::dvec2((low + high) * 0.5f);
    size = std::max(high.x - low.x, high.y - low.y) * 1.025f + 4.0f;
    for (Segment &s : out)
    {
        s.p0 -= glm::vec2(center);
        s.p1 -= glm::vec2(center);
    }
    return out;
}

// One texel of the bands and the calm strips (that engine's fft_shore_field.comp main, its candidates every segment
// whose reach covers the texel; positions from the grid's centre).
void RasterTexel(const std::vector<Segment> &segments, const std::vector<uint32_t> &candidates, glm::vec2 world,
                 float feather, glm::vec4 &field, glm::vec4 &calm)
{
    float nearest = 1e30f, best_inside = -1e30f;
    bool inside_winner = false;
    uint32_t winner = 0xffffffffu, calm_winner = 0xffffffffu;
    field = calm = glm::vec4(0.0f);
    for (const uint32_t id : candidates)
    {
        const Segment &s = segments[id];
        float t = 0.0f, travel = 0.0f, width = 0.0f;
        glm::vec2 seaward(0.0f);
        if (s.calm > 0.0f)
        {
            const float reach = s.calm + feather;
            if (SampleBand(s, world, -s.n0 * reach, -s.n1 * reach, feather, 0.0f, reach, t, travel, width, seaward))
            {
                const float inside = std::min(travel, s.calm - travel);
                if (inside > best_inside || (inside == best_inside && id < calm_winner))
                {
                    best_inside = inside;
                    calm_winner = id;
                    const glm::vec2 edge = s.p1 - s.p0;
                    const glm::vec2 normal = glm::normalize(glm::vec2(-edge.y, edge.x));
                    const float projection = glm::dot(seaward, normal);
                    const glm::vec2 gradient = std::abs(projection) > 0.01f ? normal / projection : seaward;
                    calm = glm::vec4(gradient, -glm::dot(s.p0, gradient), s.calm);
                }
            }
        }
        if (s.strength <= 0.0f)
            continue;
        if (s.mode >= 2.0f)
        {
            if (!SampleBand(s, world, s.n0 * s.w0, s.n1 * s.w1, feather, feather, 0.0f, t, travel, width, seaward))
                continue;
        }
        else
        {
            const glm::vec2 edge = s.p1 - s.p0;
            const float raw = glm::dot(world - s.p0, edge) / glm::dot(edge, edge);
            if ((s.mode > 0.5f && raw < 0.0f) || (s.end_cap > 0.5f && raw > 1.0f))
                continue;
            t = std::clamp(raw, 0.0f, 1.0f);
            const glm::vec2 offset = world - (s.p0 + edge * t);
            seaward = glm::mix(s.n0, s.n1, t);
            const float normal_length = glm::length(seaward);
            if (normal_length < 0.0001f)
                continue;
            seaward /= normal_length;
            travel = (glm::dot(offset, seaward) >= 0.0f ? 1.0f : -1.0f) * glm::length(offset);
            width = s.w0 + (s.w1 - s.w0) * t;
        }
        const float d = std::abs(travel);
        if (travel < -feather || travel > width + feather)
            continue;
        const bool inside = travel >= 0.0f && travel < width;
        if (!inside && inside_winner)
            continue;
        if (inside == inside_winner && (d > nearest || (d == nearest && id >= winner)))
            continue;
        float weight = s.strength;
        if (s.length > 0.0f)
        {
            const float along = s.along + t * glm::distance(s.p0, s.p1);
            const float fade = std::min(0.35f * width, 0.15f * s.length);
            weight *= Smoothstep(0.0f, fade, std::min(along, s.length - along));
        }
        if (weight <= 0.0001f)
            continue;
        nearest = d;
        winner = id;
        inside_winner = inside;
        // The local wave plane: interpolating planes recovers the travel at any point between texels.
        const glm::vec2 inward = -seaward / width;
        const float intercept = travel / width + glm::dot(world, inward);
        field = glm::vec4(intercept, inward, 1.0f) * weight;
    }
}

// Squared distances (in texels) to the nearest zero of `f` along a line (Felzenszwalb and Huttenlocher 2012).
void DistanceLine(const std::vector<float> &f, std::vector<float> &d)
{
    const int n = static_cast<int>(f.size());
    std::vector<int> v(n);
    std::vector<float> z(n + 1);
    int k = 0;
    v[0] = 0;
    z[0] = -1e30f;
    z[1] = 1e30f;
    for (int q = 1; q < n; ++q)
    {
        float s = 0.0f;
        while (true)
        {
            s = ((f[q] + q * q) - (f[v[k]] + v[k] * v[k])) / (2.0f * (q - v[k]));
            if (s > z[k] || k == 0)
                break;
            --k;
        }
        if (s <= z[k])
        {
            v[k] = q;
            z[k + 1] = 1e30f;
            continue;
        }
        ++k;
        v[k] = q;
        z[k] = s;
        z[k + 1] = 1e30f;
    }
    k = 0;
    for (int q = 0; q < n; ++q)
    {
        while (z[k + 1] < q)
            ++k;
        d[q] = (q - v[k]) * (q - v[k]) + f[v[k]];
    }
}
} // namespace

glm::vec2 SurfVariationPhase(glm::dvec2 center)
{
    const auto wrap = [](double v) {
        return static_cast<float>(v - std::floor(v / (2.0 * std::numbers::pi)) * 2.0 * std::numbers::pi);
    };
    return {wrap(center.x * kLongSet.x + center.y * kLongSet.y), wrap(center.x * kShortSet.x + center.y * kShortSet.y)};
}

Shore::Shore(const scene_data::SurfMap *surf, const SceneLand *land, const std::vector<glm::vec3> *floor,
             float full_depth, std::optional<scene_data::FftIslandWaves> island)
    : full_depth_(full_depth)
{
    constexpr int n = kGrid;
    std::vector<Segment> segments;
    if (surf)
    {
        segments = Segments(*surf, surf_center_, surf_size_);
        profile_ = surf->profile;
        sea_blend_ = surf->profile.sea_blend_percent * 0.01f;
    }
    const bool with_land = land && land->size > 0 && island;
    const bool with_floor = floor && floor->size() >= 3;
    texels_.assign(static_cast<size_t>(2 + with_land + with_floor) * n * n * 4, 0.0f);
    if (!segments.empty())
    {
        const float step = surf_size_ / n;
        const float feather = std::max(0.75f, 1.5f * step);
        // Candidates per block of 8 x 8 texels, as that engine's work groups gather them.
        constexpr int kBlock = 8;
        const int blocks = n / kBlock;
        std::vector<std::vector<uint32_t>> candidates(static_cast<size_t>(blocks) * blocks);
        for (uint32_t id = 0; id < segments.size(); ++id)
        {
            const Segment &s = segments[id];
            calm_strips_ = calm_strips_ || s.calm > 0.0f;
            const float margin = std::max(s.calm, std::max(s.w0, s.w1)) + feather;
            const glm::vec2 lo = glm::min(s.p0, s.p1) - margin, hi = glm::max(s.p0, s.p1) + margin;
            const auto block = [&](float v) {
                return std::clamp(static_cast<int>(std::floor((v + 0.5f * surf_size_) / (step * kBlock))), 0,
                                  blocks - 1);
            };
            for (int by = block(lo.y); by <= block(hi.y); ++by)
                for (int bx = block(lo.x); bx <= block(hi.x); ++bx)
                    candidates[static_cast<size_t>(by) * blocks + bx].push_back(id);
        }
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
            {
                const glm::vec2 world = glm::vec2(-0.5f * surf_size_) + (glm::vec2(x, y) + 0.5f) * step;
                glm::vec4 field, calm;
                RasterTexel(segments, candidates[static_cast<size_t>(y / kBlock) * blocks + x / kBlock], world, feather,
                            field, calm);
                float *f = &texels_[(static_cast<size_t>(y) * n + x) * 4];
                float *c = &texels_[(static_cast<size_t>(n + y) * n + x) * 4];
                for (int i = 0; i < 4; ++i)
                {
                    f[i] = field[i];
                    c[i] = calm[i];
                }
            }
    }
    else
        surf_size_ = 0.0f;
    if (with_land)
    {
        island_ = *island;
        const float side = std::max(land->step_x, land->step_z) * land->size + 2.0f * island->outer_distance;
        land_texel_ = side / n;
        land_origin_ =
            glm::dvec2(land->x0 + 0.5 * land->step_x * land->size, land->z0 + 0.5 * land->step_z * land->size) -
            glm::dvec2(0.5 * side);
        constexpr float kFar = 1e20f;
        std::vector<float> grid(static_cast<size_t>(n) * n, kFar);
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
            {
                const double wx = land_origin_.x + (x + 0.5) * land_texel_,
                             wz = land_origin_.y + (y + 0.5) * land_texel_;
                const auto cx = static_cast<int64_t>(std::floor((wx - land->x0) / land->step_x));
                const auto cz = static_cast<int64_t>(std::floor((wz - land->z0) / land->step_z));
                if (cx >= 0 && cz >= 0 && cx < land->size && cz < land->size &&
                    land->land[static_cast<size_t>(cz) * land->size + cx])
                    grid[static_cast<size_t>(y) * n + x] = 0.0f;
            }
        std::vector<float> line(n), out(n);
        for (int y = 0; y < n; ++y)
        {
            std::copy_n(grid.begin() + static_cast<ptrdiff_t>(y) * n, n, line.begin());
            DistanceLine(line, out);
            std::copy_n(out.begin(), n, grid.begin() + static_cast<ptrdiff_t>(y) * n);
        }
        for (int x = 0; x < n; ++x)
        {
            for (int y = 0; y < n; ++y)
                line[y] = grid[static_cast<size_t>(y) * n + x];
            DistanceLine(line, out);
            for (int y = 0; y < n; ++y)
                texels_[(static_cast<size_t>(2 * n + y) * n + x) * 4] = std::sqrt(out[y]) * land_texel_;
        }
    }
    if (with_floor)
        RasterFloor(*floor, with_land ? 3 : 2);
}

// That engine's sea floor map: a square over the triangles' extent (widened by 256/255), each texel the height of
// the highest triangle whose plane covers its centre, coverage 1 there (0 where none does).
void Shore::RasterFloor(const std::vector<glm::vec3> &floor, int block)
{
    constexpr int n = kGrid;
    glm::vec2 lo(std::numeric_limits<float>::max()), hi(std::numeric_limits<float>::lowest());
    for (const glm::vec3 &p : floor)
    {
        lo = glm::min(lo, glm::vec2(p.x, p.z));
        hi = glm::max(hi, glm::vec2(p.x, p.z));
    }
    const float side = std::max({hi.x - lo.x, hi.y - lo.y, 1.0f}) * (256.0f / 255.0f);
    floor_texel_ = side / n;
    floor_origin_ = glm::dvec2(0.5f * (lo + hi)) - glm::dvec2(0.5 * side);
    float *texels = &texels_[static_cast<size_t>(block) * n * n * 4];
    for (size_t t = 0; t + 2 < floor.size(); t += 3)
    {
        const auto at = [&](size_t i) {
            return glm::vec2((glm::dvec2(floor[t + i].x, floor[t + i].z) - floor_origin_) / double(floor_texel_));
        };
        const glm::vec2 a = at(0), b = at(1), c = at(2);
        const float area = (c.y - a.y) * (b.x - a.x) - (b.y - a.y) * (c.x - a.x);
        if (std::abs(area) < 1e-8f)
            continue;
        const glm::vec2 tlo = glm::max(glm::min(a, glm::min(b, c)) - 0.5f, glm::vec2(0.0f));
        const glm::vec2 thi = glm::min(glm::max(a, glm::max(b, c)) - 0.5f, glm::vec2(n - 1.0f));
        for (int y = static_cast<int>(std::ceil(tlo.y)); y <= static_cast<int>(std::floor(thi.y)); ++y)
            for (int x = static_cast<int>(std::ceil(tlo.x)); x <= static_cast<int>(std::floor(thi.x)); ++x)
            {
                const glm::vec2 p(x + 0.5f, y + 0.5f);
                const float wa = ((b.x - p.x) * (c.y - p.y) - (c.x - p.x) * (b.y - p.y)) / area;
                const float wb = ((c.x - p.x) * (a.y - p.y) - (a.x - p.x) * (c.y - p.y)) / area;
                const float wc = 1.0f - wa - wb;
                if (std::min({wa, wb, wc}) < -1e-5f)
                    continue;
                const float height = wa * floor[t].y + wb * floor[t + 1].y + wc * floor[t + 2].y;
                float *texel = &texels[(static_cast<size_t>(y) * n + x) * 4];
                if (texel[1] == 0.0f || height > texel[0])
                {
                    texel[0] = height;
                    texel[1] = 1.0f;
                }
            }
    }
}

// Texel (tx, tz) of a block (0 bands, 1 calm strips, 2 land) bilinear between the four nearest, edges clamped: as
// sea_surface.sh seaShoreTexel.
glm::vec4 Shore::Texel(int block, float tx, float tz) const
{
    constexpr int n = kGrid;
    tx = std::clamp(tx, 0.0f, static_cast<float>(n - 1));
    tz = std::clamp(tz, 0.0f, static_cast<float>(n - 1));
    const int x0 = static_cast<int>(std::floor(tx)), z0 = static_cast<int>(std::floor(tz));
    const int x1 = std::min(x0 + 1, n - 1), z1 = std::min(z0 + 1, n - 1);
    const float fx = tx - static_cast<float>(x0), fz = tz - static_cast<float>(z0);
    const auto at = [&](int x, int z) {
        const float *t = &texels_[(static_cast<size_t>(block * n + z) * n + x) * 4];
        return glm::vec4(t[0], t[1], t[2], t[3]);
    };
    return glm::mix(glm::mix(at(x0, z0), at(x1, z0), fx), glm::mix(at(x0, z1), at(x1, z1), fx), fz);
}

// The band grid's texel at `offset` metres from its centre, 0 outside it.
glm::vec4 Shore::Grid(int block, glm::vec2 offset, float size) const
{
    const glm::vec2 uv = offset / size + 0.5f;
    if (uv.x < 0.0f || uv.y < 0.0f || uv.x > 1.0f || uv.y > 1.0f)
        return glm::vec4(0.0f);
    return Texel(block, uv.x * kGrid - 0.5f, uv.y * kGrid - 0.5f);
}

float Shore::IslandWeight(float x, float z) const
{
    if (!HasLand())
        return 1.0f;
    const glm::vec2 t = glm::vec2(glm::dvec2(x, z) - land_origin_) / land_texel_ - 0.5f;
    if (t.x < -0.5f || t.y < -0.5f || t.x > kGrid - 0.5f || t.y > kGrid - 0.5f)
        return 1.0f;
    const float distance = Texel(2, t.x, t.y).x;
    if (distance >= island_.outer_distance)
        return 1.0f;
    if (distance <= island_.inner_distance)
        return island_.near_strength;
    const float s = (distance - island_.inner_distance) / (island_.outer_distance - island_.inner_distance);
    const float u = s / std::max(island_.curve * (1.0f - s) + s, 1e-12f);
    return island_.near_strength + (1.0f - island_.near_strength) * u * u * (3.0f - 2.0f * u);
}

SurfBand Shore::Band(float x, float z) const
{
    if (!HasSurf())
        return {};
    const glm::vec2 offset(glm::dvec2(x, z) - surf_center_);
    const glm::vec4 s = Grid(0, offset, surf_size_);
    if (s.w <= 0.0001f)
        return {};
    const glm::vec3 plane = glm::vec3(s) / s.w;
    const glm::vec2 inward(plane.y, plane.z);
    const float inverse_width = glm::length(inward);
    if (inverse_width < 0.00001f)
        return {};
    const float fraction = plane.x - glm::dot(offset, inward);
    const float travel = fraction / inverse_width;
    const float sea =
        sea_blend_ > 0.0f ? 1.0f - Smoothstep(1.0f - sea_blend_, 1.0f, fraction) : (fraction < 1.0f ? 1.0f : 0.0f);
    return {travel, inward, s.w * Smoothstep(-1.5f, -0.1f, travel) * sea};
}

float Shore::FftWeight(const SurfBand &band) const
{
    const float depth = 8.0f * std::clamp(band.travel * glm::length(band.inward), 0.0f, 1.0f);
    const float shallow = kFftMinimum + (1.0f - kFftMinimum) * Smoothstep(0.0f, std::max(full_depth_, 0.001f), depth);
    return 1.0f + (shallow - 1.0f) * std::clamp(band.coverage, 0.0f, 1.0f);
}

float Shore::WaveWeight(float x, float z) const
{
    if (!calm_strips_)
        return 1.0f;
    const glm::vec2 offset(glm::dvec2(x, z) - surf_center_);
    const glm::vec4 strip = Grid(1, offset, surf_size_);
    if (strip.w <= 0.0001f)
        return 1.0f;
    const float inland = glm::dot(offset, glm::vec2(strip)) + strip.z;
    return 1.0f - Smoothstep(0.0f, 0.75f, std::min(inland, strip.w - inland));
}

void Shore::Apply(float x, float z, double time, SurfacePoint &sum) const
{
    const auto scale = [](SurfacePoint &p, glm::vec3 k) {
        p.offset *= k;
        p.along_x *= k;
        p.along_z *= k;
    };
    const SurfBand band = Band(x, z);
    scale(sum, glm::vec3(FftWeight(band)));
    if (band.coverage > 0.0001f && profile_.height > 0.0f)
    {
        // The breaking waves (that engine's surf_wave and surf_profile_displacement), and their change along x and z
        // through the phase.
        const glm::vec2 dir = band.inward / std::max(glm::length(band.inward), 0.00001f);
        const glm::vec2 offset(glm::dvec2(x, z) - surf_center_);
        const glm::vec2 shore = offset + dir * band.travel;
        const glm::vec2 phase0 = SurfVariationPhase(surf_center_);
        const float cycles = static_cast<float>(time) * profile_.speed / profile_.spacing;
        const float long_arg = glm::dot(shore, kLongSet) + phase0.x + cycles * 0.57f;
        const float short_arg = glm::dot(shore, kShortSet) + phase0.y - cycles * 0.81f;
        const float long_set = std::sin(long_arg), short_set = std::sin(short_arg);
        const float variation = profile_.variation;
        const float phase =
            kTwoPi * (band.travel / profile_.spacing + cycles) + variation * (1.6f * long_set + 0.9f * short_set);
        const float envelope = 1.0f + (0.66f + 0.22f * long_set + 0.12f * short_set - 1.0f) * variation;
        const float height = profile_.height * band.coverage * envelope;
        const float base = std::sin(phase) + 0.22f * std::sin(2.0f * phase - 0.55f);
        const float positive = std::max(base, 0.0f);
        const float steep = profile_.steepness, horizontal = std::max(steep, 1.0f);
        const float max_slope = 1.44f * horizontal * std::pow(1.22f, horizontal - 1.0f);
        const float push = std::min(1.79f * height, 0.8f * profile_.spacing / (kTwoPi * max_slope));
        const float forward = push * std::pow(positive, horizontal);
        const float rise = (std::pow(positive, steep) + 0.32f * std::min(base, 0.0f)) * height;
        const float d_base = std::cos(phase) + 0.44f * std::cos(2.0f * phase - 0.55f);
        const float p = std::max(positive, 1e-6f);
        const float d_rise =
            base > 0.0f ? height * steep * std::pow(p, steep - 1.0f) * d_base : height * 0.32f * d_base;
        const float d_forward = base > 0.0f ? push * horizontal * std::pow(p, horizontal - 1.0f) * d_base : 0.0f;
        // The phase falls shoreward; the variation's sets move with the shore point across the band.
        const auto across = [&](glm::vec2 k) { return k - dir * glm::dot(dir, k); };
        const glm::vec2 d_phase =
            -dir * (kTwoPi / profile_.spacing) +
            variation * (1.6f * std::cos(long_arg) * across(kLongSet) + 0.9f * std::cos(short_arg) * across(kShortSet));
        sum.offset += glm::vec3(dir.x * forward, rise, dir.y * forward);
        const auto change = [&](float d) {
            return glm::vec3(dir.x * d_forward * d, d_rise * d, dir.y * d_forward * d);
        };
        sum.along_x += change(d_phase.x);
        sum.along_z += change(d_phase.y);
    }
    if (calm_strips_)
    {
        const float weight = WaveWeight(x, z);
        if (weight > 0.0f)
        {
            // Crests pushed from the seaward side stay out of the calm strip.
            const float pushed = WaveWeight(x + sum.offset.x, z + sum.offset.z);
            scale(sum, glm::vec3(pushed, 1.0f, pushed));
        }
        scale(sum, glm::vec3(weight));
    }
}

void Shore::Registers(double origin_x, double origin_z, double time, float out[7][4]) const
{
    for (int r = 0; r < 7; ++r)
        for (int i = 0; i < 4; ++i)
            out[r][i] = 0.0f;
    if (HasSurf())
    {
        const glm::vec2 phase = SurfVariationPhase(surf_center_);
        out[0][0] = static_cast<float>(surf_center_.x - origin_x);
        out[0][1] = static_cast<float>(surf_center_.y - origin_z);
        out[0][2] = surf_size_;
        out[0][3] = sea_blend_;
        out[1][0] = profile_.height;
        out[1][1] = profile_.spacing;
        out[1][2] = profile_.speed;
        out[1][3] = profile_.steepness;
        out[2][0] = static_cast<float>(time);
        out[2][1] = profile_.variation;
        out[2][2] = phase.x;
        out[2][3] = phase.y;
        out[3][0] = kFftMinimum;
        out[3][1] = full_depth_;
        out[3][2] = calm_strips_ ? 1.0f : 0.0f;
    }
    if (HasLand())
    {
        out[4][0] = static_cast<float>(land_origin_.x - origin_x);
        out[4][1] = static_cast<float>(land_origin_.y - origin_z);
        out[4][2] = land_texel_;
        out[5][0] = island_.near_strength;
        out[5][1] = island_.inner_distance;
        out[5][2] = island_.outer_distance;
        out[5][3] = island_.curve;
    }
    if (HasFloor())
    {
        out[6][0] = static_cast<float>(floor_origin_.x - origin_x);
        out[6][1] = static_cast<float>(floor_origin_.y - origin_z);
        out[6][2] = floor_texel_;
        out[6][3] = static_cast<float>(HasLand() ? 3 : 2);
    }
}
} // namespace storm::sea::ocean
