#include "prop_collision.hpp"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace storm::location
{
namespace
{
// Ground-plane cell of the triangle grid: props are about a metre across, so a character's move touches a few cells.
constexpr float kCell = 2.0f;
constexpr float kTiny = 1e-12f;

int32_t CellOf(float v)
{
    return static_cast<int32_t>(std::floor(v / kCell));
}

uint64_t CellKey(int32_t x, int32_t z)
{
    return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) | static_cast<uint32_t>(z);
}

glm::vec2 Ground(const glm::vec3 &v)
{
    return {v.x, v.z};
}

// The polygon's part on one side of a horizontal plane (keepAbove: y >= level, else y <= level).
int ClipY(const glm::vec3 *in, int n, float level, bool keepAbove, glm::vec3 *out)
{
    int m = 0;
    for (int i = 0; i < n; ++i)
    {
        const glm::vec3 &a = in[i];
        const glm::vec3 &b = in[(i + 1) % n];
        const float da = keepAbove ? a.y - level : level - a.y;
        const float db = keepAbove ? b.y - level : level - b.y;
        if (da >= 0.0f)
            out[m++] = a;
        if ((da < 0.0f) != (db < 0.0f))
            out[m++] = a + (b - a) * (da / (da - db));
    }
    return m;
}

void Consider(PropHit &best, float t, const glm::vec2 &normal)
{
    if (t < 0.0f || t > 1.0f || (best.hit && t >= best.t))
        return;
    best = {true, t, normal};
}

// A circle at c moved by d against the segment a-b.
void SweepSegment(const glm::vec2 &c, const glm::vec2 &d, float r, const glm::vec2 &a, const glm::vec2 &b,
                  PropHit &best)
{
    const glm::vec2 e = b - a;
    const float len2 = glm::dot(e, e);
    const float u0 = len2 > kTiny ? std::clamp(glm::dot(c - a, e) / len2, 0.0f, 1.0f) : 0.0f;
    const glm::vec2 away = c - (a + e * u0);
    const float dist2 = glm::dot(away, away);
    if (dist2 < r * r)
    {
        // Already touching: only the motion towards the segment is stopped (not one along it, where the clipped
        // polygon's rounding leaves a cosine of about 1e-7).
        if (dist2 > kTiny && glm::dot(d, away) < -1e-5f * std::sqrt(glm::dot(d, d) * dist2))
            Consider(best, 0.0f, away / std::sqrt(dist2));
        else if (dist2 <= kTiny)
            Consider(best, 0.0f, -glm::normalize(d));
        return;
    }
    if (len2 > kTiny)
    {
        glm::vec2 n = glm::normalize(glm::vec2(-e.y, e.x));
        float s0 = glm::dot(c - a, n);
        if (s0 < 0.0f)
        {
            n = -n;
            s0 = -s0;
        }
        const float approach = -glm::dot(d, n);
        if (approach > 0.0f)
        {
            const float t = (s0 - r) / approach;
            const float u = glm::dot(c + d * t - a, e) / len2;
            if (u >= 0.0f && u <= 1.0f)
                Consider(best, t, n);
        }
    }
    for (const glm::vec2 &p : {a, b})
    {
        const glm::vec2 m = c - p;
        const float qa = glm::dot(d, d);
        const float qb = glm::dot(m, d);
        const float disc = qb * qb - qa * (glm::dot(m, m) - r * r);
        if (disc < 0.0f)
            continue;
        const float t = (-qb - std::sqrt(disc)) / qa;
        Consider(best, t, glm::normalize(m + d * t));
    }
}

// The convex outline of the points, counter-clockwise (Andrew's monotone chain).
std::vector<glm::vec2> ConvexHull(std::vector<glm::vec2> &points)
{
    std::sort(points.begin(), points.end(),
              [](const glm::vec2 &a, const glm::vec2 &b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    const auto turn = [](const glm::vec2 &o, const glm::vec2 &a, const glm::vec2 &b) {
        return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
    };
    std::vector<glm::vec2> hull(2 * points.size());
    size_t k = 0;
    for (size_t i = 0; i < points.size(); ++i)
    {
        while (k >= 2 && turn(hull[k - 2], hull[k - 1], points[i]) <= 0.0f)
            --k;
        hull[k++] = points[i];
    }
    for (size_t i = points.size() - 1, lower = k + 1; i-- > 0;)
    {
        while (k >= lower && turn(hull[k - 2], hull[k - 1], points[i]) <= 0.0f)
            --k;
        hull[k++] = points[i];
    }
    hull.resize(k > 1 ? k - 1 : k);
    return hull;
}

// Whether c is strictly inside a convex polygon with an area (a segment has none).
bool Inside(const glm::vec2 &c, const glm::vec2 *p, int n)
{
    if (n < 3)
        return false;
    bool left = false, right = false;
    float area = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const glm::vec2 &a = p[i];
        const glm::vec2 &b = p[(i + 1) % n];
        area += a.x * b.y - b.x * a.y;
        const float side = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        left |= side >= -1e-7f;
        right |= side <= 1e-7f;
    }
    return std::abs(area) > 1e-8f && left != right;
}
} // namespace

void PropCollision::Build(const std::vector<std::vector<PropTriangle>> &props)
{
    triangles_.clear();
    propOf_.clear();
    cells_.clear();
    for (uint32_t prop = 0; prop < props.size(); ++prop)
        for (const PropTriangle &t : props[prop])
        {
            const auto i = static_cast<uint32_t>(triangles_.size());
            triangles_.push_back(t);
            propOf_.push_back(prop);
            const float x0 = std::min({t[0].x, t[1].x, t[2].x}), x1 = std::max({t[0].x, t[1].x, t[2].x});
            const float z0 = std::min({t[0].z, t[1].z, t[2].z}), z1 = std::max({t[0].z, t[1].z, t[2].z});
            for (int32_t x = CellOf(x0); x <= CellOf(x1); ++x)
                for (int32_t z = CellOf(z0); z <= CellOf(z1); ++z)
                    cells_[CellKey(x, z)].push_back(i);
        }
}

bool PropCollision::Touches(const glm::vec2 &lo, const glm::vec2 &hi) const
{
    for (int32_t x = CellOf(lo.x); x <= CellOf(hi.x); ++x)
        for (int32_t z = CellOf(lo.y); z <= CellOf(hi.y); ++z)
            if (cells_.contains(CellKey(x, z)))
                return true;
    return false;
}

std::vector<uint32_t> PropCollision::Near(const glm::vec2 &lo, const glm::vec2 &hi) const
{
    std::vector<uint32_t> near;
    for (int32_t x = CellOf(lo.x); x <= CellOf(hi.x); ++x)
        for (int32_t z = CellOf(lo.y); z <= CellOf(hi.y); ++z)
            if (const auto cell = cells_.find(CellKey(x, z)); cell != cells_.end())
                near.insert(near.end(), cell->second.begin(), cell->second.end());
    std::sort(near.begin(), near.end());
    near.erase(std::unique(near.begin(), near.end()), near.end());
    return near;
}

std::vector<PropCollision::Polygon> PropCollision::Slab(const std::vector<uint32_t> &near, const glm::vec2 &lo,
                                                        const glm::vec2 &hi, float low, float high) const
{
    std::vector<Polygon> polygons;
    for (const uint32_t i : near)
    {
        const PropTriangle &t = triangles_[i];
        if (std::max({t[0].y, t[1].y, t[2].y}) < low || std::min({t[0].y, t[1].y, t[2].y}) > high ||
            std::max({t[0].x, t[1].x, t[2].x}) < lo.x || std::min({t[0].x, t[1].x, t[2].x}) > hi.x ||
            std::max({t[0].z, t[1].z, t[2].z}) < lo.y || std::min({t[0].z, t[1].z, t[2].z}) > hi.y)
            continue;
        glm::vec3 above[5], slab[5];
        const int na = ClipY(t.data(), 3, low, true, above);
        if (na < 2)
            continue;
        const int ns = ClipY(above, na, high, false, slab);
        if (ns < 2)
            continue;
        Polygon &polygon = polygons.emplace_back(Polygon{propOf_[i], ns, {}});
        for (int k = 0; k < ns; ++k)
            polygon.p[k] = Ground(slab[k]);
    }
    return polygons;
}

PropHit PropCollision::Sweep(const glm::vec3 &from, const glm::vec3 &to, float radius, float height) const
{
    const glm::vec2 a = Ground(from), b = Ground(to);
    if (!Touches(glm::min(a, b) - radius, glm::max(a, b) + radius))
        return {};
    return SweepAmong(Near(glm::min(a, b) - radius, glm::max(a, b) + radius), from, to, radius, height);
}

PropHit PropCollision::SweepAmong(const std::vector<uint32_t> &near, const glm::vec3 &from, const glm::vec3 &to,
                                  float radius, float height) const
{
    PropHit best;
    const glm::vec2 c = Ground(from);
    const glm::vec2 d = Ground(to) - c;
    if (glm::dot(d, d) <= kTiny)
        return best;
    const std::vector<Polygon> polygons =
        Slab(near, glm::min(c, c + d) - radius, glm::max(c, c + d) + radius, std::min(from.y, to.y) + kStep,
             std::max(from.y, to.y) + height - kHeadClearance);
    std::vector<uint32_t> embedded;
    for (const Polygon &polygon : polygons)
        if (Inside(c, polygon.p, polygon.n))
            embedded.push_back(polygon.prop);
    // A character that starts inside a prop (placed there, or the prop appeared on it) is not held by that prop, so
    // it can always walk out. Caribbean Legend's engine holds it per triangle when it moves deeper; there the inner
    // edge between the two triangles of a crate's top becomes a wall and holds a character walking out.
    for (const Polygon &polygon : polygons)
        if (std::find(embedded.begin(), embedded.end(), polygon.prop) == embedded.end())
            for (int k = 0; k < polygon.n; ++k)
                SweepSegment(c, d, radius, polygon.p[k], polygon.p[(k + 1) % polygon.n], best);
    return best;
}

bool PropCollision::Free(const glm::vec3 &at, float radius, float height) const
{
    const glm::vec2 c = Ground(at);
    if (!Touches(c - radius, c + radius))
        return true;
    // The whole of each prop over the cells around, not only its part within the radius: its outline is needed.
    const glm::vec2 everywhere(std::numeric_limits<float>::max());
    const std::vector<Polygon> polygons =
        Slab(Near(c - radius, c + radius), -everywhere, everywhere, at.y + kStep, at.y + height - kHeadClearance);
    // Inside a prop's outline counts as taken even where only its walls reach the slab (a crate taller than the
    // character projects its sides as bare segments).
    std::unordered_map<uint32_t, std::vector<glm::vec2>> outlines;
    for (const Polygon &polygon : polygons)
        outlines[polygon.prop].insert(outlines[polygon.prop].end(), polygon.p, polygon.p + polygon.n);
    for (auto &[prop, points] : outlines)
        if (const std::vector<glm::vec2> hull = ConvexHull(points);
            Inside(c, hull.data(), static_cast<int>(hull.size())))
            return false;
    for (const Polygon &polygon : polygons)
    {
        for (int k = 0; k < polygon.n; ++k)
        {
            const glm::vec2 &a = polygon.p[k];
            const glm::vec2 e = polygon.p[(k + 1) % polygon.n] - a;
            const float len2 = glm::dot(e, e);
            const float u = len2 > kTiny ? std::clamp(glm::dot(c - a, e) / len2, 0.0f, 1.0f) : 0.0f;
            const glm::vec2 away = c - (a + e * u);
            if (glm::dot(away, away) < radius * radius)
                return false;
        }
    }
    return true;
}

bool PropCollision::Clear(const glm::vec3 &from, const glm::vec3 &to, float radius, float height) const
{
    const glm::vec2 a = Ground(from), b = Ground(to);
    const glm::vec2 lo = glm::min(a, b) - radius, hi = glm::max(a, b) + radius;
    if (!Touches(lo, hi))
        return true;
    const std::vector<uint32_t> near = Near(lo, hi);
    // Over a slope, swept in steps of a quarter metre as Caribbean Legend's engine does, so the step and head limits
    // follow the floor; on the level one sweep has the same limits.
    const int steps =
        std::fabs(to.y - from.y) <= kStep ? 1 : std::max(1, static_cast<int>(std::ceil(glm::distance(a, b) * 4.0f)));
    glm::vec3 previous = from;
    for (int k = 1; k <= steps; ++k)
    {
        const glm::vec3 next = from + (to - from) * (static_cast<float>(k) / static_cast<float>(steps));
        if (SweepAmong(near, previous, next, radius, height).hit)
            return false;
        previous = next;
    }
    return true;
}

glm::vec3 PropCollision::MoveAndSlide(const glm::vec3 &from, const glm::vec3 &to, float radius, float height,
                                      bool &hit) const
{
    // Caribbean Legend's engine gives a move five contacts (a corner takes two), then the character stops.
    constexpr int kContacts = 5;
    // The slide keeps a little wider than the final check (Sweep with `radius`), so where it ends passes that check.
    constexpr float kSlideMargin = 0.002f;
    radius += kSlideMargin;
    hit = false;
    glm::vec3 pos = from;
    glm::vec3 rest = to - from;
    for (int contact = 0; contact < kContacts; ++contact)
    {
        const PropHit h = Sweep(pos, pos + rest, radius, height);
        if (!h.hit)
            return pos + rest;
        hit = true;
        const float length = std::sqrt(rest.x * rest.x + rest.z * rest.z);
        const float t = std::max(0.0f, h.t - (length > 1e-7f ? kSkin / length : 0.0f));
        pos += rest * t;
        rest *= 1.0f - t;
        const float into = h.normal.x * rest.x + h.normal.y * rest.z;
        if (into < 0.0f)
        {
            rest.x -= h.normal.x * into;
            rest.z -= h.normal.y * into;
        }
        if (std::sqrt(rest.x * rest.x + rest.z * rest.z) < 1e-4f)
            return pos;
    }
    return pos;
}

} // namespace storm::location
