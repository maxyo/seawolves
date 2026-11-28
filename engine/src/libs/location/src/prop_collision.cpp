#include "prop_collision.hpp"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>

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

struct Polygon
{
    uint32_t prop;
    int n;
    glm::vec2 p[5];
};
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

PropHit PropCollision::Sweep(const glm::vec3 &from, const glm::vec3 &to, float radius, float height) const
{
    PropHit best;
    const glm::vec2 c = Ground(from);
    const glm::vec2 d = Ground(to) - c;
    if (triangles_.empty() || glm::dot(d, d) <= kTiny)
        return best;
    const float low = std::min(from.y, to.y) + kStep;
    const float high = std::max(from.y, to.y) + height - kHeadClearance;

    std::vector<uint32_t> near;
    const glm::vec2 lo = glm::min(c, c + d) - radius, hi = glm::max(c, c + d) + radius;
    for (int32_t x = CellOf(lo.x); x <= CellOf(hi.x); ++x)
        for (int32_t z = CellOf(lo.y); z <= CellOf(hi.y); ++z)
            if (const auto cell = cells_.find(CellKey(x, z)); cell != cells_.end())
                near.insert(near.end(), cell->second.begin(), cell->second.end());
    std::sort(near.begin(), near.end());
    near.erase(std::unique(near.begin(), near.end()), near.end());

    std::vector<Polygon> polygons;
    std::vector<uint32_t> embedded;
    for (const uint32_t i : near)
    {
        const PropTriangle &t = triangles_[i];
        if (std::max({t[0].y, t[1].y, t[2].y}) < low || std::min({t[0].y, t[1].y, t[2].y}) > high)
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
        if (Inside(c, polygon.p, ns))
            embedded.push_back(polygon.prop);
    }
    // A character that starts inside a prop (placed there, or the prop appeared on it) is not held by that prop, so
    // it can always walk out. Caribbean Legend's engine holds it per triangle when it moves deeper; there the inner
    // edge between the two triangles of a crate's top becomes a wall and holds a character walking out.
    for (const Polygon &polygon : polygons)
        if (std::find(embedded.begin(), embedded.end(), polygon.prop) == embedded.end())
            for (int k = 0; k < polygon.n; ++k)
                SweepSegment(c, d, radius, polygon.p[k], polygon.p[(k + 1) % polygon.n], best);
    return best;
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
