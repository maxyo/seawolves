#include "ocean_shore.hpp"

#include "ocean_field.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <tuple>
#include <utility>

namespace storm::sea::ocean
{
namespace
{
constexpr float kTwoPi = 2.0f * std::numbers::pi_v<float>;

// The breakers' slow variation: two trains of long crests fixed to the world (sea_surface.sh SEA_TRAIN_A/B): their
// wavelength and heading, their drift per surf cycle, how much they bend the breakers' phase and lull their height.
struct Train
{
    float metres, degrees, drift, bend, lull;
    glm::vec2 Wavevector() const
    {
        const float k = 2.0f * std::numbers::pi_v<float> / metres, a = degrees * std::numbers::pi_v<float> / 180.0f;
        return k * glm::vec2(std::cos(a), std::sin(a));
    }
};
constexpr Train kTrains[2] = {{46.0f, 34.0f, 0.6f, 1.5f, 0.2f}, {29.0f, 116.0f, -0.75f, 1.0f, 0.15f}};
// The breakers' height where both trains are at their lowest is 0.65 - 0.2 - 0.15 of the full height.
constexpr float kLullBase = 0.65f;

// The breaker's profile over one wave (sea_surface.sh seaCrestShape): a first harmonic with a lagging second one, a
// second-order Stokes shape whose shoreward face is the steeper; its value and its change with the phase.
constexpr float kHarmonic = 0.2f, kHarmonicLag = 0.6f;
glm::vec2 CrestShape(float phase)
{
    return {std::sin(phase) + kHarmonic * std::sin(2.0f * phase - kHarmonicLag),
            std::cos(phase) + 2.0f * kHarmonic * std::cos(2.0f * phase - kHarmonicLag)};
}
// Below the mean line the trough sinks this share of the profile; ahead of the crest it is pushed shoreward by up to
// this many times its height.
constexpr float kTrough = 0.3f, kPushPerHeight = 1.8f;

// The steepest change of max(shape, 0)^power over a wave, sampled.
float SteepestRise(float power)
{
    constexpr int kSamples = 4096;
    float steepest = 0.0f;
    for (int i = 0; i < kSamples; ++i)
    {
        const glm::vec2 c = CrestShape(kTwoPi * static_cast<float>(i) / kSamples);
        if (c.x > 0.0f)
            steepest = std::max(steepest, std::abs(power * std::pow(c.x, power - 1.0f) * c.y));
    }
    return steepest;
}

float Smoothstep(float e0, float e1, float x)
{
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
float Cross(glm::vec2 a, glm::vec2 b)
{
    return a.x * b.y - a.y * b.x;
}

// One segment of a painted stroke, positions from the band grid's centre.
struct Segment
{
    glm::vec2 from, to;         // the shoreline's ends
    glm::vec2 out_from, out_to; // unit seaward directions at the ends
    float width_from = 0.0f, width_to = 0.0f;
    float strength = 0.0f;
    float start = 0.0f;             // metres of the stroke before `from`
    float stroke_length = 0.0f;     // the whole open stroke (0: closed, no ends to fade)
    float calm_reach = 0.0f;        // metres of calm water landward (0: none)
    bool painted_direction = false; // an end carries a painted direction: cross-sections between the two
    bool open_start = false, open_end = false;

    glm::vec2 Edge() const
    {
        return to - from;
    }
};

// Where a texel meets a segment's sweep of cross-sections.
struct CrossSection
{
    float along = 0.0f;  // 0 at `from` .. 1 at `to`
    float metres = 0.0f; // signed distance from the shoreline along the cross-section
    float span = 0.0f;   // the cross-section's length there
    glm::vec2 heading{0.0f};
};

// The roots of a x^2 + b x + c inside [lo, hi], the cancellation-free form for the smaller one (Press et al.,
// Numerical Recipes, 5.6); `tiny` the size under which a coefficient counts as zero.
int QuadraticRoots(float a, float b, float c, float tiny, float out[2])
{
    if (std::abs(a) <= tiny)
    {
        if (std::abs(b) <= tiny)
            return 0;
        out[0] = -c / b;
        return 1;
    }
    const float disc = b * b - 4.0f * a * c;
    if (disc < 0.0f)
        return 0;
    const float q = -0.5f * (b + std::copysign(std::sqrt(disc), b));
    if (q == 0.0f)
    {
        out[0] = -0.5f * b / a;
        return 1;
    }
    out[0] = c / q;
    out[1] = q / a;
    return 2;
}

// The cross-sections of a segment sweep the quad from + u edge + s (side_from + u (side_to - side_from)), u and s in
// [0, 1]. A texel inside it is found by inverting that bilinear map (Quilez, "Inverse bilinear interpolation":
// cross the equation with the cross-section through the texel, a quadratic in s, then u by projection). `keep`
// decides on (metres, span); of what it keeps, the hit nearest the shoreline wins.
template <typename Keep>
std::optional<CrossSection> Invert(const Segment &seg, glm::vec2 texel, glm::vec2 side_from, glm::vec2 side_to,
                                   Keep keep)
{
    const glm::vec2 edge = seg.Edge(), h = texel - seg.from, turn = side_to - side_from;
    const float scale = glm::length(edge) * std::max(glm::length(side_from), glm::length(side_to));
    float s[2];
    const int n = QuadraticRoots(Cross(turn, side_from), Cross(h, turn) + Cross(edge, side_from), Cross(h, edge),
                                 2e-6f * std::max(scale, 1.0f), s);
    std::optional<CrossSection> best;
    for (int i = 0; i < n; ++i)
    {
        const glm::vec2 line = edge + s[i] * turn;
        const float line2 = glm::dot(line, line);
        if (line2 <= 0.0f)
            continue;
        const float u = glm::dot(h - s[i] * side_from, line) / line2;
        if (u < -2e-5f || u > 1.0f + 2e-5f)
            continue;
        const glm::vec2 side = side_from + std::clamp(u, 0.0f, 1.0f) * turn;
        const float span = glm::length(side);
        if (span < 1e-3f)
            continue;
        const CrossSection hit{std::clamp(u, 0.0f, 1.0f), s[i] * span, span, side / span};
        if (keep(hit.metres, span) && (!best || std::abs(hit.metres) < std::abs(best->metres)))
            best = hit;
    }
    return best;
}

// Without painted directions a band is measured from the nearest point of the shoreline along the blended normal.
std::optional<CrossSection> Nearest(const Segment &seg, glm::vec2 texel)
{
    const glm::vec2 edge = seg.Edge();
    const float u = glm::dot(texel - seg.from, edge) / glm::dot(edge, edge);
    if ((seg.open_start && u < 0.0f) || (seg.open_end && u > 1.0f))
        return std::nullopt;
    const float at = std::clamp(u, 0.0f, 1.0f);
    const glm::vec2 normal = glm::mix(seg.out_from, seg.out_to, at);
    const float length = glm::length(normal);
    if (length < 1e-4f)
        return std::nullopt;
    const glm::vec2 away = texel - (seg.from + at * edge);
    const float distance = glm::length(away);
    return CrossSection{at, glm::dot(away, normal) < 0.0f ? -distance : distance,
                        glm::mix(seg.width_from, seg.width_to, at), normal / length};
}

// The calm strip a texel lies deepest in: (the landward depth's gradient, its offset, the strip's depth), 0 none.
glm::vec4 CalmTexel(const std::vector<Segment> &segments, const std::vector<uint32_t> &candidates, glm::vec2 texel,
                    float feather)
{
    glm::vec4 out(0.0f);
    float deepest = -std::numeric_limits<float>::max();
    for (const uint32_t id : candidates) // ascending ids: a tie keeps the first
    {
        const Segment &seg = segments[id];
        if (seg.calm_reach <= 0.0f)
            continue;
        const float reach = seg.calm_reach + feather;
        const auto hit = Invert(seg, texel, -reach * seg.out_from, -reach * seg.out_to,
                                [&](float m, float) { return m > -feather && m < reach; });
        if (!hit)
            continue;
        const float depth = std::min(hit->metres, seg.calm_reach - hit->metres);
        if (depth <= deepest)
            continue;
        deepest = depth;
        // The depth along the slanted cross-section as a plane: the segment's own normal over its share of it.
        const glm::vec2 normal = glm::normalize(glm::vec2(-seg.Edge().y, seg.Edge().x));
        const float share = glm::dot(hit->heading, normal);
        const glm::vec2 gradient = std::abs(share) > 0.01f ? normal / share : hit->heading;
        out = glm::vec4(gradient, -glm::dot(seg.from, gradient), seg.calm_reach);
    }
    return out;
}

// The surf band a texel belongs to, as the plane of (metres seaward / width) premultiplied by the stroke's strength
// (open ends faded): a band the texel is inside beats a feathered margin, then the nearest shoreline, then the first.
glm::vec4 BandTexel(const std::vector<Segment> &segments, const std::vector<uint32_t> &candidates, glm::vec2 texel,
                    float feather)
{
    glm::vec4 out(0.0f);
    std::tuple<bool, float> rank{true, std::numeric_limits<float>::max()}; // (outside, distance): smaller wins
    for (const uint32_t id : candidates)
    {
        const Segment &seg = segments[id];
        if (seg.strength <= 0.0f)
            continue;
        const auto hit = seg.painted_direction
                             ? Invert(seg, texel, seg.width_from * seg.out_from, seg.width_to * seg.out_to,
                                      [&](float m, float span) { return m > -feather && m < span + feather; })
                             : Nearest(seg, texel);
        if (!hit || hit->metres < -feather || hit->metres > hit->span + feather)
            continue;
        const std::tuple<bool, float> mine{hit->metres < 0.0f || hit->metres >= hit->span, std::abs(hit->metres)};
        if (!(mine < rank))
            continue;
        float weight = seg.strength;
        if (seg.stroke_length > 0.0f)
        {
            const float at = seg.start + hit->along * glm::length(seg.Edge());
            const float ramp = std::min(0.3f * hit->span, seg.stroke_length / 6.0f);
            weight *= Smoothstep(0.0f, ramp, std::min(at, seg.stroke_length - at));
        }
        if (weight <= 1e-4f)
            continue;
        rank = mine;
        const glm::vec2 slope = -hit->heading / hit->span; // fraction of the width per metre, shoreward
        out = weight * glm::vec4(hit->metres / hit->span + glm::dot(texel, slope), slope, 1.0f);
    }
    return out;
}

// Each point's seaward direction: the painted one, else the mean of the left normals of the edges that meet there.
std::vector<glm::vec2> Headings(const scene_data::SurfStroke &stroke)
{
    const size_t count = stroke.points.size();
    const auto left = [&](size_t i) {
        const scene_data::SurfPoint &a = stroke.points[i], &b = stroke.points[(i + 1) % count];
        const glm::vec2 d(b.x - a.x, b.z - a.z);
        const float l = glm::length(d);
        return l > 0.0f ? glm::vec2(-d.y, d.x) / l : glm::vec2(0.0f);
    };
    std::vector<glm::vec2> headings;
    headings.reserve(count);
    for (size_t i = 0; i < count; ++i)
    {
        const scene_data::SurfPoint &point = stroke.points[i];
        glm::vec2 h(0.0f);
        if (point.direction)
            h = {(*point.direction)[0], (*point.direction)[1]};
        else
        {
            if (stroke.closed || i + 1 < count)
                h += left(i);
            if (stroke.closed || i > 0)
                h += left((i + count - 1) % count);
            if (const float l = glm::length(h); l > 0.0f)
                h /= l;
        }
        headings.push_back(stroke.flip ? -h : h);
    }
    return headings;
}

// The strokes cut into segments (world metres); strokes with neither surf nor calm water are left out.
std::vector<Segment> CutStrokes(const scene_data::SurfMap &surf)
{
    std::vector<Segment> segments;
    for (const scene_data::SurfStroke &stroke : surf.strokes)
    {
        const float calm = stroke.suppress_waves ? stroke.suppression_distance : 0.0f;
        const size_t count = stroke.points.size();
        if (count < 2 || (stroke.strength <= 0.0f && calm <= 0.0f))
            continue;
        const std::vector<glm::vec2> headings = Headings(stroke);
        const size_t edges = stroke.closed ? count : count - 1;
        const size_t first = segments.size();
        float walked = 0.0f;
        for (size_t i = 0; i < edges; ++i)
        {
            const size_t j = (i + 1) % count;
            const scene_data::SurfPoint &a = stroke.points[i], &b = stroke.points[j];
            Segment seg;
            seg.from = {a.x, a.z};
            seg.to = {b.x, b.z};
            const float length = glm::length(seg.Edge());
            if (length < 0.01f)
                continue;
            seg.out_from = headings[i];
            seg.out_to = headings[j];
            seg.width_from = a.width;
            seg.width_to = b.width;
            seg.strength = stroke.strength;
            seg.start = walked;
            seg.calm_reach = calm;
            seg.painted_direction = a.direction.has_value() || b.direction.has_value();
            seg.open_start = !stroke.closed && i == 0;
            seg.open_end = !stroke.closed && i + 1 == edges;
            segments.push_back(seg);
            walked += length;
        }
        if (!stroke.closed)
            for (size_t k = first; k < segments.size(); ++k)
                segments[k].stroke_length = walked;
    }
    return segments;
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

glm::vec2 SurfTrainPhases(glm::dvec2 point)
{
    const auto phase = [&](const Train &t) {
        const glm::dvec2 k(t.Wavevector());
        const double v = glm::dot(point, k);
        return static_cast<float>(v - 2.0 * std::numbers::pi * std::floor(v / (2.0 * std::numbers::pi)));
    };
    return {phase(kTrains[0]), phase(kTrains[1])};
}

Shore::Shore(const scene_data::SurfMap *surf, const SceneLand *land, const std::vector<glm::vec3> *floor,
             float full_depth, std::optional<scene_data::FftIslandWaves> island, const std::vector<glm::vec3> *ground)
    : full_depth_(full_depth)
{
    if (ground && ground->size() >= 3)
        RasterGround(*ground);
    constexpr int n = kGrid;
    std::vector<Segment> segments;
    if (surf)
    {
        segments = CutStrokes(*surf);
        if (!segments.empty())
        {
            // The grid: a square over everything the bands and strips reach, a little larger so none touches its edge.
            glm::vec2 lo(std::numeric_limits<float>::max()), hi(std::numeric_limits<float>::lowest());
            for (const Segment &seg : segments)
            {
                const float out = std::max(seg.width_from, seg.width_to);
                for (const glm::vec2 p : {seg.from, seg.to})
                    for (const glm::vec2 h : {seg.out_from, seg.out_to})
                        for (const glm::vec2 q : {p, p + out * h, p - seg.calm_reach * h})
                        {
                            lo = glm::min(lo, q);
                            hi = glm::max(hi, q);
                        }
            }
            surf_center_ = glm::dvec2(0.5f * (lo + hi));
            surf_size_ = 1.025f * std::max(hi.x - lo.x, hi.y - lo.y) + 4.0f;
            for (Segment &seg : segments)
            {
                seg.from -= glm::vec2(surf_center_);
                seg.to -= glm::vec2(surf_center_);
            }
        }
        profile_ = surf->profile;
        sea_blend_ = surf->profile.sea_blend_percent * 0.01f;
        // The breaker's face folds over where the shoreward push outruns the phase's fall across the band (push x
        // steepest rise x 2 pi / spacing = 1); the push leans it at most about a third of the way there.
        if (profile_.spacing > 0.0f)
            fold_push_ = 0.35f * profile_.spacing / (kTwoPi * SteepestRise(std::max(profile_.steepness, 1.0f)));
    }
    const bool with_land = land && land->size > 0 && island;
    const bool with_floor = floor && floor->size() >= 3;
    texels_.assign(static_cast<size_t>(2 + with_land + with_floor) * n * n * 4, 0.0f);
    if (!segments.empty())
    {
        const float step = surf_size_ / n;
        const float feather = std::max(0.75f, 1.5f * step);
        // Each block of 8 x 8 texels lists the segments whose reach overlaps it.
        constexpr int kBlock = 8;
        const int blocks = n / kBlock;
        std::vector<std::vector<uint32_t>> candidates(static_cast<size_t>(blocks) * blocks);
        for (uint32_t id = 0; id < segments.size(); ++id)
        {
            const Segment &seg = segments[id];
            calm_strips_ = calm_strips_ || seg.calm_reach > 0.0f;
            const float margin = std::max({seg.calm_reach, seg.width_from, seg.width_to}) + feather;
            const glm::vec2 lo = glm::min(seg.from, seg.to) - margin, hi = glm::max(seg.from, seg.to) + margin;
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
                const glm::vec2 texel = glm::vec2(-0.5f * surf_size_) + (glm::vec2(x, y) + 0.5f) * step;
                const std::vector<uint32_t> &near = candidates[static_cast<size_t>(y / kBlock) * blocks + x / kBlock];
                const glm::vec4 band = BandTexel(segments, near, texel, feather);
                const glm::vec4 calm = CalmTexel(segments, near, texel, feather);
                std::copy_n(&band[0], 4, &texels_[(static_cast<size_t>(y) * n + x) * 4]);
                std::copy_n(&calm[0], 4, &texels_[(static_cast<size_t>(n + y) * n + x) * 4]);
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

namespace
{
// The extent of `triangles` in x, z.
std::pair<glm::vec2, glm::vec2> Extent(const std::vector<glm::vec3> &triangles)
{
    glm::vec2 lo(std::numeric_limits<float>::max()), hi(std::numeric_limits<float>::lowest());
    for (const glm::vec3 &p : triangles)
    {
        lo = glm::min(lo, glm::vec2(p.x, p.z));
        hi = glm::max(hi, glm::vec2(p.x, p.z));
    }
    return {lo, hi};
}

// Each texel centre of an n x n grid at `origin` with `texel` metres a side that a triangle of `triangles` covers, with
// the triangle's height there: take(x, y, height).
template <typename Take>
void RasterTriangles(const std::vector<glm::vec3> &triangles, glm::dvec2 origin, float texel, int n, Take take)
{
    for (size_t t = 0; t + 2 < triangles.size(); t += 3)
    {
        const auto at = [&](size_t i) {
            return glm::vec2((glm::dvec2(triangles[t + i].x, triangles[t + i].z) - origin) / double(texel));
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
                take(x, y, wa * triangles[t].y + wb * triangles[t + 1].y + wc * triangles[t + 2].y);
            }
    }
}
} // namespace

// The sea floor seen from above: a square over the triangles' extent (widened by 256/255), each texel the height of
// the highest triangle over its centre and a coverage of 1 there (0 where none is).
void Shore::RasterFloor(const std::vector<glm::vec3> &floor, int block)
{
    constexpr int n = kGrid;
    const auto [lo, hi] = Extent(floor);
    const float side = std::max({hi.x - lo.x, hi.y - lo.y, 1.0f}) * (256.0f / 255.0f);
    floor_texel_ = side / n;
    floor_origin_ = glm::dvec2(0.5f * (lo + hi)) - glm::dvec2(0.5 * side);
    float *texels = &texels_[static_cast<size_t>(block) * n * n * 4];
    RasterTriangles(floor, floor_origin_, floor_texel_, n, [&](int x, int y, float height) {
        float *texel = &texels[(static_cast<size_t>(y) * n + x) * 4];
        if (texel[1] == 0.0f || height > texel[0])
        {
            texel[0] = height;
            texel[1] = 1.0f;
        }
    });
}

void Shore::RasterGround(const std::vector<glm::vec3> &ground)
{
    constexpr int n = kGrid;
    const auto [lo, hi] = Extent(ground);
    const float extent = std::max(hi.x - lo.x, hi.y - lo.y);
    ground_.side = std::max(extent + 2.0f, extent * 1.025f);
    ground_.origin = glm::dvec2(0.5f * (lo + hi)) - glm::dvec2(0.5 * ground_.side);
    ground_.heights.assign(static_cast<size_t>(n) * n, GroundGrid::kNoGround);
    RasterTriangles(ground, ground_.origin, ground_.side / n, n, [&](int x, int y, float height) {
        float &texel = ground_.heights[static_cast<size_t>(y) * n + x];
        texel = std::max(texel, height);
    });
    constexpr int blocks = n / kGroundBlock;
    ground_blocks_.assign(static_cast<size_t>(blocks) * blocks,
                          {std::numeric_limits<float>::max(), std::numeric_limits<float>::lowest()});
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++)
            if (const float height = ground_.heights[static_cast<size_t>(y) * n + x]; height != GroundGrid::kNoGround)
            {
                glm::vec2 &block = ground_blocks_[static_cast<size_t>(y / kGroundBlock) * blocks + x / kGroundBlock];
                block = {std::min(block.x, height), std::max(block.y, height)};
            }
}

bool Shore::GroundWithin(glm::dvec2 at, float reach, float low, float high) const
{
    if (!HasGround())
        return false;
    constexpr int blocks = kGrid / kGroundBlock;
    const double side = ground_.side / blocks;
    for (int y = 0; y < blocks; y++)
        for (int x = 0; x < blocks; x++)
        {
            const glm::vec2 block = ground_blocks_[static_cast<size_t>(y) * blocks + x];
            const glm::dvec2 corner = ground_.origin + glm::dvec2(x, y) * side;
            const glm::dvec2 nearest = glm::clamp(at, corner, corner + side);
            if (block.x <= high && block.y >= low && glm::distance(at, nearest) <= reach)
                return true;
        }
    return false;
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
    const glm::vec4 texel = Grid(0, offset, surf_size_);
    if (texel.w <= 1e-4f)
        return {};
    const glm::vec2 slope = glm::vec2(texel.y, texel.z) / texel.w;
    const float per_metre = glm::length(slope);
    if (per_metre < 1e-5f)
        return {};
    const float across = texel.x / texel.w - glm::dot(offset, slope);
    const float metres = across / per_metre;
    const float to_sea = sea_blend_ > 0.0f ? 1.0f - Smoothstep(1.0f - sea_blend_, 1.0f, across) : (across <= 1.0f);
    return {metres, slope, texel.w * to_sea * Smoothstep(-1.5f, 0.0f, metres)};
}

float Shore::FftWeight(const SurfBand &band) const
{
    const float depth = 8.0f * std::clamp(band.travel * glm::length(band.inward), 0.0f, 1.0f);
    const float shallow = glm::mix(kFftMinimum, 1.0f, Smoothstep(0.0f, std::max(full_depth_, 0.001f), depth));
    return glm::mix(1.0f, shallow, std::clamp(band.coverage, 0.0f, 1.0f));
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
    if (band.coverage > 1e-4f && profile_.height > 0.0f)
    {
        const glm::vec2 shoreward = glm::normalize(band.inward);
        const glm::vec2 offset(glm::dvec2(x, z) - surf_center_);
        const glm::vec2 foot = offset + shoreward * band.travel;
        const float cycles = static_cast<float>(time) * profile_.speed / profile_.spacing;
        // The trains at the shore point: the phase's bend, the height's lull and the bend's change across the band.
        const glm::vec2 start = SurfTrainPhases(surf_center_);
        float bend = 0.0f, lull = kLullBase;
        glm::vec2 bend_slope(0.0f);
        for (int i = 0; i < 2; ++i)
        {
            const glm::vec2 k = kTrains[i].Wavevector();
            const float arg = glm::dot(foot, k) + start[i] + cycles * kTrains[i].drift;
            bend += kTrains[i].bend * std::sin(arg);
            lull += kTrains[i].lull * std::sin(arg);
            bend_slope += kTrains[i].bend * std::cos(arg) * (k - shoreward * glm::dot(shoreward, k));
        }
        const float amount = profile_.variation;
        const float k = kTwoPi / profile_.spacing;
        const glm::vec2 crest = CrestShape(k * band.travel + kTwoPi * cycles + amount * bend);
        const float height = profile_.height * band.coverage * glm::mix(1.0f, lull, amount);
        const float steep = profile_.steepness, lean = std::max(steep, 1.0f);
        const float push = std::min(kPushPerHeight * height, fold_push_);
        const float up = std::max(crest.x, 0.0f), up_safe = std::max(up, 1e-6f);
        const float rise = height * (std::pow(up, steep) + kTrough * std::min(crest.x, 0.0f));
        const float forward = push * std::pow(up, lean);
        // Rise and push per radian of phase; the phase falls shoreward and bends with the trains.
        const glm::vec2 per_phase =
            crest.y * (crest.x > 0.0f ? glm::vec2(height * steep * std::pow(up_safe, steep - 1.0f),
                                                  push * lean * std::pow(up_safe, lean - 1.0f))
                                      : glm::vec2(kTrough * height, 0.0f));
        const glm::vec2 phase_slope = amount * bend_slope - shoreward * k;
        const glm::vec3 per_step(shoreward.x * per_phase.y, per_phase.x, shoreward.y * per_phase.y);
        sum.offset += glm::vec3(shoreward.x * forward, rise, shoreward.y * forward);
        sum.along_x += per_step * phase_slope.x;
        sum.along_z += per_step * phase_slope.y;
    }
    if (calm_strips_)
    {
        const float weight = WaveWeight(x, z);
        if (weight > 0.0f)
        {
            // Crests pushed in from the seaward side stay out of the strip.
            const float held = WaveWeight(x + sum.offset.x, z + sum.offset.z);
            scale(sum, glm::vec3(held, 1.0f, held));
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
        const glm::vec2 phase = SurfTrainPhases(surf_center_);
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
        out[3][3] = fold_push_;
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
