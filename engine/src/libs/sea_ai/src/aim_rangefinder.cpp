#include "aim_rangefinder.hpp"

#include <glm/geometric.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace storm::sea_ai::rangefinder
{
namespace
{
constexpr float kBand = 200.0f;
constexpr float kBandShrink = 0.8f;
constexpr size_t kMaxVertices = 0x7ff8; // their mesh's vertex budget
constexpr int kMaxShips = 128;
constexpr float kFortClusterRadius = 150.0f;

// Colours of their chart (ARGB).
constexpr uint32_t kPlate = 0x70081014;
constexpr uint32_t kPlateEdge = 0x00081014;
constexpr uint32_t kShadow = 0x00081014; // the shadow over the dial takes its alpha per vertex
constexpr uint32_t kTint = 0x268ba9a0;
constexpr uint32_t kGuide = 0x69c3be9d;
constexpr uint32_t kGuideLabel = 0xbedcdac3;
constexpr uint32_t kBase = 0xdce7c27d;
constexpr uint32_t kMaxRangeArc = 0xbed6aa70;
constexpr uint32_t kMinRangeArc = 0x96bc876c;
constexpr uint32_t kLockedCannon = 0x00fff5b4;
constexpr uint32_t kAim = 0xffffffe6;
constexpr uint32_t kAimOutline = 0xff1c201c;
constexpr uint32_t kOwnShip = 0xe6172b30;
constexpr uint32_t kLight = 0xf0ffe190;

// The own ship's hull outline, bow up, in HUD scale units.
constexpr std::array<glm::vec2, 9> kHull = {{{0.0f, 18.0f},
                                             {3.5f, 12.0f},
                                             {5.5f, 5.0f},
                                             {5.2f, -6.0f},
                                             {3.6f, -15.0f},
                                             {-3.6f, -15.0f},
                                             {-5.2f, -6.0f},
                                             {-5.5f, 5.0f},
                                             {-3.5f, 12.0f}}};

uint32_t WithAlpha(uint32_t color, float alpha)
{
    return (static_cast<uint32_t>(std::lround(std::clamp(alpha, 0.0f, 255.0f))) << 24) | (color & 0xFFFFFF);
}

uint32_t Alpha(uint32_t color)
{
    return color >> 24;
}

uint32_t LerpColor(uint32_t a, uint32_t b, float t)
{
    uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8)
    {
        const float ca = static_cast<float>(a >> shift & 0xFF), cb = static_cast<float>(b >> shift & 0xFF);
        out |= static_cast<uint32_t>(std::lround((cb - ca) * t + ca)) << shift;
    }
    return out;
}

float Clamp01(float x)
{
    return std::clamp(x, 0.0f, 1.0f);
}

// A line a x + b y + c: inside where positive.
struct Plane
{
    float a, b, c;

    float At(glm::vec2 p) const
    {
        return a * p.x + b * p.y + c;
    }
};

// The plane through p0 -> p1 with the inside on its right in screen space (y down).
Plane EdgePlane(glm::vec2 p0, glm::vec2 p1)
{
    const glm::vec2 d = p1 - p0;
    const float len = glm::length(d);
    if (len <= 0.0001f)
        return {0.0f, 0.0f, 0.0f};
    const float a = -d.y / len, b = d.x / len;
    return {a, b, -(a * p0.x + b * p0.y)};
}

struct ColoredPoint
{
    glm::vec2 p;
    uint32_t color;
};

class Chart
{
  public:
    explicit Chart(const Input &in) : in_(in), L_(in.layout)
    {
    }

    Output Run();

  private:
    struct Arc
    {
        float d = 0.0f;
        glm::vec2 label{};
        float halfWidth = 0.0f;
        std::string text;
        uint32_t arcColor = 0, labelColor = 0;
        float width = 0.0f;
        bool dashed = false;
        bool labelled = false;
        float fade = 1.0f;
    };

    float Radius(float d) const
    {
        return Compress(d) * L_.pixelsPerMetre;
    }
    glm::vec2 AtAngle(float d, float angle) const
    {
        const float r = Radius(d);
        return {L_.x0 + std::sin(angle) * r, L_.originY - std::cos(angle) * r};
    }
    // A point `side` metres right of the board's base centre and `forward` metres along its axis.
    glm::vec2 Local(float side, float forward) const
    {
        const float len = std::sqrt(side * side + forward * forward);
        const float f = len <= 0.001f ? L_.pixelsPerMetre : Compress(len) / len * L_.pixelsPerMetre;
        return {L_.x0 + f * side, L_.originY - f * forward};
    }
    glm::vec2 World(glm::vec2 p) const
    {
        const glm::vec2 d = p - in_.centre;
        return Local(d.x * in_.axis.y - d.y * in_.axis.x, glm::dot(d, in_.axis));
    }
    // The angle either side of the axis an arc at `d` spans: the zone's wedge widened by the board's base.
    float Extent(float d) const
    {
        const float v = Clamp01(std::cos(in_.halfZone) * in_.halfWidth / std::max(d, 0.001f));
        return std::min(std::asin(v) + in_.halfZone, std::numbers::pi_v<float> / 2.0f);
    }

    // How far inside the chart a point is (negative outside) and the alpha factor of that.
    float Inside(glm::vec2 p) const;
    float Fade(glm::vec2 p) const;

    void Tri(ColoredPoint a, ColoredPoint b, ColoredPoint c, bool clip = true);
    void Tri(glm::vec2 a, glm::vec2 b, glm::vec2 c, uint32_t color)
    {
        Tri({a, color}, {b, color}, {c, color});
    }
    void Line(glm::vec2 p0, glm::vec2 p1, uint32_t color, float width, bool caps, float soft);

    void AddArc(float d, uint32_t color, float width, bool dashed, bool labelled);
    void DrawArc(const Arc &arc);
    void ArcSpan(const Arc &arc, float r, float a0, float a1);

    void Plate(const std::vector<glm::vec2> &wedge);
    void DialShadow(const std::vector<glm::vec2> &plate8, const std::vector<glm::vec2> &plate14);
    void Ships();
    void Forts();
    void FortFill(ColoredPoint a, ColoredPoint b, ColoredPoint c, uint32_t color, int depth);
    void AimMark();
    void OwnShip();

    const Input &in_;
    const Layout &L_;
    Output out_;
    float clip_ = 0.0f;
    std::vector<Plane> planes_;
    float innerRadius_ = 0.0f;
    glm::vec2 aim_{};
    std::vector<Arc> arcs_;
};

void Chart::Tri(ColoredPoint a, ColoredPoint b, ColoredPoint c, bool clip)
{
    std::array<ColoredPoint, 3> in{a, b, c};
    std::array<ColoredPoint, 6> poly{};
    size_t n = 0;
    if (!clip)
    {
        poly[0] = a, poly[1] = b, poly[2] = c;
        n = 3;
    }
    else
    {
        // keep what lies over the clip line
        ColoredPoint prev = in[2];
        for (const auto &cur : in)
        {
            if ((prev.p.y <= clip_) != (cur.p.y <= clip_))
            {
                const float t = (clip_ - prev.p.y) / (cur.p.y - prev.p.y);
                poly[n++] = {{(cur.p.x - prev.p.x) * t + prev.p.x, clip_}, LerpColor(prev.color, cur.color, t)};
            }
            if (cur.p.y <= clip_)
                poly[n++] = cur;
            prev = cur;
        }
    }
    for (size_t i = 2; i < n; i++)
    {
        if (out_.triangles.size() + 3 > kMaxVertices)
        {
            out_.full = true;
            return;
        }
        for (const auto &v : {poly[0], poly[i - 1], poly[i]})
            out_.triangles.push_back({v.p.x, v.p.y, v.color});
    }
}

// An antialiased line: a core of `width - soft` in full colour, edges fading out to `width + soft`, and with `caps`
// half a pixel of fade past each end.
void Chart::Line(glm::vec2 p0, glm::vec2 p1, uint32_t color, float width, bool caps, float soft)
{
    const glm::vec2 d = p1 - p0;
    const float len = glm::length(d);
    if (len < 0.001f)
        return;
    const glm::vec2 u = d / len, n(-u.y, u.x);
    const uint32_t clear = color & 0xFFFFFF;
    const glm::vec2 core = n * std::max((width - soft) * 0.5f, 0.01f), outer = n * ((width + soft) * 0.5f);
    Tri(p0 - core, p0 + core, p1 + core, color);
    Tri(p1 - core, p1 + core, p0 - core, color);
    for (const float side : {-1.0f, 1.0f})
    {
        const glm::vec2 in0 = p0 + side * core, in1 = p1 + side * core;
        const glm::vec2 out0 = p0 + side * outer, out1 = p1 + side * outer;
        Tri({in0, color}, {out0, clear}, {out1, clear});
        Tri({in0, color}, {out1, clear}, {in1, color});
    }
    if (caps)
    {
        for (const auto &[p, dir] : {std::pair{p0, -u}, std::pair{p1, u}})
        {
            const glm::vec2 tip = p + dir * 0.5f;
            Tri({p - core, color}, {p + core, color}, {tip + outer, clear});
            Tri({p - core, color}, {tip + outer, clear}, {tip - outer, clear});
        }
    }
}

float Chart::Inside(glm::vec2 p) const
{
    float d = in_.screenW + in_.screenH;
    for (const auto &plane : planes_)
        d = std::min(d, plane.At(p));
    if (innerRadius_ > 0.0f)
        d = std::min(d, glm::length(p - glm::vec2(L_.x0, L_.originY)) - innerRadius_);
    return d;
}

// Full inside the chart, half at 10 px outside, gone at 14 px.
float Chart::Fade(glm::vec2 p) const
{
    const float d = Inside(p);
    if (d < -10.0f)
        return Clamp01(d * 0.25f + 3.5f) * 0.5f;
    if (d < 0.0f)
        return Clamp01(d * 0.1f + 1.0f) * 0.4f + 0.5f;
    return Clamp01(d * 0.25f) * 0.1f + 0.9f;
}

// An arc of distance `d`; one close to an arc added before it fades, as its label does near the aim.
void Chart::AddArc(float d, uint32_t color, float width, bool dashed, bool labelled)
{
    if (d < 20.0f)
        return;
    const float s = L_.s;
    const glm::vec2 top = AtAngle(d, 0.0f);
    Arc arc;
    arc.d = d;
    arc.width = width;
    arc.dashed = dashed;
    arc.labelled = labelled && in_.fontHeight >= 1;
    arc.label = {top.x, std::min(top.y, clip_ - s * 6.0f)};
    if (arc.labelled)
    {
        arc.text = std::to_string(static_cast<int>(std::round(d)));
        arc.halfWidth = std::floor(in_.textWidth(arc.text, out_.textScale)) * 0.5f;
    }
    float fade = 1.0f;
    for (const auto &other : arcs_)
    {
        if (!(other.fade > 0.0f))
            continue;
        float lo, hi;
        if (!arc.labelled && !other.labelled)
        {
            lo = (width + other.width) * 0.5f;
            hi = lo + s;
        }
        else
        {
            lo = s * 2.0f;
            hi = s * 14.0f;
        }
        const float gap = std::abs(top.y - (L_.originY - Radius(other.d)));
        float f;
        if (gap >= hi)
        {
            const float t = Clamp01((gap - hi) * (0.25f / s));
            f = (0.45f - t * 0.3f) * t * t + 0.85f;
        }
        else
        {
            const float t = Clamp01((gap - lo) / (hi - lo));
            f = (2.55f - t * 1.7f) * t * t;
        }
        fade = std::min(fade, 1.0f - (1.0f - f) * other.fade);
    }
    arc.fade = fade;
    uint32_t label = arc.labelled && color == kGuide ? kGuideLabel : color;
    label = WithAlpha(label, std::round(static_cast<float>(Alpha(label)) * fade));
    if (arc.labelled && std::abs(aim_.x - arc.label.x) <= s * 4.0f + arc.halfWidth &&
        std::abs(aim_.y - arc.label.y) <= s * 10.0f)
        label = (label & 0xFFFFFF) | ((label & 0xFE000000) >> 1);
    arc.labelColor = label;
    arc.arcColor = WithAlpha(color, std::round(static_cast<float>(Alpha(color)) * fade));
    arcs_.push_back(std::move(arc));
}

void Chart::ArcSpan(const Arc &arc, float r, float a0, float a1)
{
    if (!(a0 < a1))
        return;
    if (!arc.dashed)
    {
        glm::vec2 prev = AtAngle(arc.d, a0);
        for (int i = 1; i <= 32; i++)
        {
            const glm::vec2 cur = AtAngle(arc.d, a0 + (a1 - a0) * static_cast<float>(i) / 32.0f);
            Line(prev, cur, arc.arcColor, arc.width, false, 1.0f);
            prev = cur;
        }
        return;
    }
    // dashes of 5 s every 8 s along the arc
    for (float a = a0; a < a1; a += L_.s * 8.0f / r)
        Line(AtAngle(arc.d, a), AtAngle(arc.d, std::min(a + L_.s * 5.0f / r, a1)), arc.arcColor, arc.width, true, 1.0f);
}

// The arc across the wedge, open around its label.
void Chart::DrawArc(const Arc &arc)
{
    if (Alpha(arc.arcColor) == 0)
        return;
    const float r = Radius(arc.d);
    if (r < 0.001f)
        return;
    const float ext = Extent(arc.d);
    if (arc.labelled)
    {
        const float gap = std::asin(Clamp01((arc.width * 0.5f + L_.s * 2.0f + arc.halfWidth) / r));
        ArcSpan(arc, r, -ext, -gap);
        ArcSpan(arc, r, gap, ext);
    }
    else
        ArcSpan(arc, r, -ext, ext);
}

std::vector<glm::vec2> ClipOver(const std::vector<glm::vec2> &poly, float y)
{
    std::vector<glm::vec2> out;
    if (poly.empty())
        return out;
    glm::vec2 prev = poly.back();
    for (const auto &cur : poly)
    {
        if ((prev.y <= y) != (cur.y <= y))
        {
            const float t = (y - prev.y) / (cur.y - prev.y);
            out.push_back({(cur.x - prev.x) * t + prev.x, y});
        }
        if (cur.y <= y)
            out.push_back(cur);
        prev = cur;
    }
    return out;
}

// The polygon grown by `by` (mitred), its corners under the clip line slid back onto it along their edge.
std::vector<glm::vec2> Grow(const std::vector<glm::vec2> &poly, float by, float clip)
{
    std::vector<glm::vec2> out;
    const size_t n = poly.size();
    for (size_t i = 0; i < n; i++)
    {
        const glm::vec2 p = poly[i], prev = poly[(i + n - 1) % n], next = poly[(i + 1) % n];
        const auto normal = [](glm::vec2 d) {
            const float len = glm::length(d);
            return len <= 0.0001f ? glm::vec2(0.0f) : glm::vec2(d.y, -d.x) / len;
        };
        const glm::vec2 n0 = normal(p - prev), n1 = normal(next - p);
        const float k = by / std::max(glm::dot(n0, n1) + 1.0f, 0.01f);
        glm::vec2 q = p + (n0 + n1) * k;
        if (clip < q.y)
        {
            const glm::vec2 e = std::abs(n0.x) <= std::abs(n1.x) ? n1 : n0;
            if (std::abs(e.x) > 0.0001f)
                q.x = (by - (clip - p.y) * e.y) / e.x + p.x;
            q.y = clip;
        }
        out.push_back(q);
    }
    return out;
}

// A dark plate under the wedge with a soft edge from 8 s to 14 s out.
void Chart::Plate(const std::vector<glm::vec2> &wedge)
{
    const float s = L_.s;
    const auto plate8 = Grow(wedge, s * 8.0f, clip_);
    const auto plate14 = Grow(wedge, s * 14.0f, clip_);
    const glm::vec2 centre(L_.x0, clip_);
    const size_t n = plate8.size();
    for (size_t i = 0; i < n; i++)
    {
        const size_t j = (i + 1) % n;
        Tri(centre, plate8[i], plate8[j], kPlate);
        Tri({plate8[i], kPlate}, {plate14[i], kPlateEdge}, {plate14[j], kPlateEdge});
        Tri({plate8[i], kPlate}, {plate14[j], kPlateEdge}, {plate8[j], kPlate});
    }
    if (n > 2)
        DialShadow(plate8, plate14);
}

// The plate's shadow continued down over the dial: a grid from 6 s over the clip line to the dial's top, shaded by
// how far inside both the plate's side edges and outside the dial's ellipse each point is.
void Chart::DialShadow(const std::vector<glm::vec2> &plate8, const std::vector<glm::vec2> &plate14)
{
    const float s = L_.s;
    const float top = clip_ - s * 6.0f;
    const size_t n = plate8.size();
    // the plate's outline runs left base, arc, right base: its first and last edges are the wedge's sides
    const Plane left = EdgePlane(plate8[0], plate8[1]), right = EdgePlane(plate8[n - 2], plate8[n - 1]);
    const auto xAt = [top](glm::vec2 a, glm::vec2 b) {
        const float dy = b.y - a.y;
        return std::abs(dy) > 0.0001f ? (top - a.y) * (b.x - a.x) / dy + a.x : a.x;
    };
    const float x0 = xAt(plate14[0], plate14[1]), x1 = xAt(plate14[n - 2], plate14[n - 1]);
    const float spread = std::min(std::max(std::abs(x1 - L_.x0), std::abs(x0 - L_.x0)) / L_.dialHalfW, 1.0f);
    const float bottom = (1.0f - std::sqrt(std::max(1.0f - spread * spread, 0.0f))) * L_.dialHalfH + clip_;
    const int cols = std::clamp(static_cast<int>(std::ceil((x1 - x0) / (s * 2.0f))), 8, 64);
    const int rows = std::clamp(static_cast<int>(std::ceil((bottom - top) / (s * 2.0f))), 1, 64);
    const auto row = [&](int j) {
        std::vector<ColoredPoint> pts;
        const float y = top + (bottom - top) * static_cast<float>(j) / static_cast<float>(rows);
        for (int i = 0; i <= cols; i++)
        {
            const float x = x0 + (x1 - x0) * static_cast<float>(i) / static_cast<float>(cols);
            const float ex = (x - L_.x0) / L_.dialHalfW, ey = (y - clip_ - L_.dialHalfH) / L_.dialHalfH;
            const float sum = ex * ex + ey * ey;
            const float grad = std::max(
                std::sqrt(ey * ey / (L_.dialHalfH * L_.dialHalfH) + ex * ex / (L_.dialHalfW * L_.dialHalfW)), 0.0001f);
            const float outside = (sum - std::sqrt(sum)) / grad;
            const glm::vec2 p(x, y);
            const float v = std::min({outside, left.At(p) + s * 6.0f, right.At(p) + s * 6.0f}) / (s * 6.0f);
            pts.push_back({p, WithAlpha(kShadow, std::round(Clamp01(v) * 112.0f))});
        }
        return pts;
    };
    auto prev = row(0);
    for (int j = 1; j <= rows; j++)
    {
        auto cur = row(j);
        for (int i = 0; i < cols; i++)
        {
            const auto &a = prev[i], &b = prev[i + 1], &c = cur[i + 1], &d = cur[i];
            if ((a.color | b.color | c.color) & 0xFF000000)
                Tri(a, b, c, false);
            if ((d.color | a.color | c.color) & 0xFF000000)
                Tri(a, c, d, false);
        }
        prev = std::move(cur);
    }
}

// Every other ship 20 m or more from the board as an arrow along its heading, in its relation's colour.
void Chart::Ships()
{
    const float s = L_.s;
    int drawn = 0;
    for (const auto &ship : in_.ships)
    {
        if (glm::length(ship.pos - in_.centre) < 20.0f)
            continue;
        const glm::vec2 p = World(ship.pos);
        const float fade = Fade(p);
        if (!(fade > 0.0f))
            continue;
        const glm::vec2 heading(std::sin(ship.ay), std::cos(ship.ay));
        const float forward = glm::dot(heading, in_.axis);
        const float side = heading.x * in_.axis.y - heading.y * in_.axis.x;
        const glm::vec2 dir(side, -forward), across(forward, side);
        const glm::vec2 base = p - dir * (s * 3.0f);
        const uint32_t color = WithAlpha(ship.color, std::round(fade * 255.0f));
        Tri(p + dir * (s * 5.0f), base + across * (s * 2.5f), base - across * (s * 2.5f), color);
        if (++drawn >= kMaxShips)
            break;
    }
}

// A fort triangle filled at 100 alpha where it lies well inside the chart, faded per corner near its edges, split
// while large so the fade follows the edge.
void Chart::FortFill(ColoredPoint a, ColoredPoint b, ColoredPoint c, uint32_t color, int depth)
{
    bool inside = true;
    for (const auto &plane : planes_)
    {
        const float da = plane.At(a.p), db = plane.At(b.p), dc = plane.At(c.p);
        if (std::max({da, db, dc}) <= -14.0f)
            return;
        if (std::min({da, db, dc}) < 4.0f)
            inside = false;
    }
    if (innerRadius_ > 0.0f)
    {
        const glm::vec2 o(L_.x0, L_.originY);
        const float near = std::max({glm::length(a.p - o), glm::length(b.p - o), glm::length(c.p - o)});
        if (innerRadius_ > 14.0f && near <= innerRadius_ - 14.0f)
            return;
        const float far = std::min({glm::length(a.p - o), glm::length(b.p - o), glm::length(c.p - o)});
        if (far < innerRadius_ + 4.0f)
            inside = false;
    }
    if (inside)
    {
        const uint32_t full = (color & 0xFFFFFF) | 0x64000000;
        Tri(a.p, b.p, c.p, full);
        return;
    }
    const float longest = std::max({glm::length(b.p - a.p), glm::length(c.p - b.p), glm::length(a.p - c.p)});
    if (depth < 4 && longest * longest > 36.0f)
    {
        const ColoredPoint ab{(a.p + b.p) * 0.5f, 0}, bc{(b.p + c.p) * 0.5f, 0}, ca{(c.p + a.p) * 0.5f, 0};
        FortFill(a, ab, ca, color, depth + 1);
        FortFill(ab, b, bc, color, depth + 1);
        FortFill(ca, bc, c, color, depth + 1);
        FortFill(ab, bc, ca, color, depth + 1);
        return;
    }
    const auto faded = [&](glm::vec2 p) { return ColoredPoint{p, WithAlpha(color, std::round(Fade(p) * 100.0f))}; };
    const ColoredPoint fa = faded(a.p), fb = faded(b.p), fc = faded(c.p);
    if ((fa.color | fb.color | fc.color) & 0xFF000000)
        Tri(fa, fb, fc);
}

std::vector<glm::vec2> Hull(std::vector<glm::vec2> pts)
{
    std::sort(pts.begin(), pts.end(), [](glm::vec2 a, glm::vec2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    pts.erase(std::unique(pts.begin(), pts.end()), pts.end());
    if (pts.size() < 3)
        return pts;
    const auto cross = [](glm::vec2 o, glm::vec2 a, glm::vec2 b) {
        return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
    };
    std::vector<glm::vec2> hull;
    for (const auto &p : pts)
    {
        while (hull.size() > 1 && !(cross(hull[hull.size() - 2], hull.back(), p) > 0.0f))
            hull.pop_back();
        hull.push_back(p);
    }
    const size_t lower = hull.size();
    for (size_t i = pts.size() - 1; i-- > 0;)
    {
        while (hull.size() > lower && !(cross(hull[hull.size() - 2], hull.back(), pts[i]) > 0.0f))
            hull.pop_back();
        hull.push_back(pts[i]);
    }
    hull.pop_back();
    return hull;
}

// Each cluster of a fort's cannons as its hull, filled and outlined in the fort's relation colour, faded at the
// chart's edges; the cannon the aim holds as a gold diamond.
void Chart::Forts()
{
    const float s = L_.s;
    for (const auto &fort : in_.forts)
        for (const auto &cluster : FortClusters(fort.cannons))
        {
            std::vector<glm::vec2> pts;
            std::optional<glm::vec2> locked;
            glm::vec2 lo(1e30f), hi(-1e30f);
            for (const uint32_t i : cluster)
            {
                const glm::vec2 p = World(fort.cannons[i]);
                pts.push_back(p);
                lo = glm::min(lo, p);
                hi = glm::max(hi, p);
                if (static_cast<int32_t>(i) == fort.lockedCannon)
                    locked = p;
            }
            bool outside = false;
            for (const auto &plane : planes_)
                if (plane.a * (plane.a < 0.0f ? lo.x : hi.x) + plane.b * (plane.b < 0.0f ? lo.y : hi.y) + plane.c <
                    -(s * 2.5f + 14.0f))
                    outside = true;
            if (outside)
                continue;
            auto hull = Hull(pts);
            float area2 = 0.0f, longest = 0.0f;
            for (size_t i = 0; i < hull.size(); i++)
            {
                const glm::vec2 a = hull[i], b = hull[(i + 1) % hull.size()];
                area2 += (b.y - hull[0].y) * (a.x - hull[0].x) - (b.x - hull[0].x) * (a.y - hull[0].y);
                longest = std::max(longest, glm::length(b - a));
            }
            if (hull.size() < 3 || std::abs(area2) < longest * 2.0f * s)
            {
                // a line or a point of cannons: their squares 2.5 s wide
                std::vector<glm::vec2> grown;
                const float r = s * 1.25f;
                for (const auto &p : hull)
                    for (const float dx : {-r, r})
                        for (const float dy : {-r, r})
                            grown.push_back(p + glm::vec2(dx, dy));
                hull = Hull(grown);
            }
            // the outline clipped to 14 px beyond the chart
            std::vector<glm::vec2> shape = hull;
            for (const auto &plane : planes_)
            {
                if (shape.empty())
                    break;
                std::vector<glm::vec2> next;
                glm::vec2 prev = shape.back();
                float dPrev = plane.At(prev) + 14.0f;
                for (const auto &cur : shape)
                {
                    const float dCur = plane.At(cur) + 14.0f;
                    if ((dPrev >= 0.0f) != (dCur >= 0.0f))
                        next.push_back(prev + (cur - prev) * (dPrev / (dPrev - dCur)));
                    if (dCur >= 0.0f)
                        next.push_back(cur);
                    prev = cur;
                    dPrev = dCur;
                }
                shape = std::move(next);
            }
            if (shape.size() < 3)
                continue;
            for (size_t i = 2; i < shape.size(); i++)
                FortFill({shape[0], 0}, {shape[i - 1], 0}, {shape[i], 0}, fort.color, 0);
            for (size_t k = 0; k < shape.size(); k++)
            {
                const glm::vec2 a = shape[k], b = shape[(k + 1) % shape.size()];
                float t0 = 0.0f, t1 = 1.0f;
                bool gone = false;
                for (const auto &plane : planes_)
                {
                    const float da = plane.At(a) + 14.0f, db = plane.At(b) + 14.0f;
                    if (da < 0.0f && db < 0.0f)
                    {
                        gone = true;
                        break;
                    }
                    if ((da < 0.0f) != (db < 0.0f))
                    {
                        const float t = da / (da - db);
                        if (da >= 0.0f)
                            t1 = std::min(t1, t);
                        else
                            t0 = std::max(t0, t);
                    }
                }
                if (gone || !(t0 < t1))
                    continue;
                const glm::vec2 from = a + (b - a) * t0, span = (b - a) * (t1 - t0);
                const int pieces = std::clamp(static_cast<int>(std::ceil(glm::length(span) * 0.5f)), 1, 512);
                for (int i = 0; i < pieces; i++)
                {
                    const glm::vec2 p0 = from + span * (static_cast<float>(i) / static_cast<float>(pieces));
                    const glm::vec2 p1 = from + span * (static_cast<float>(i + 1) / static_cast<float>(pieces));
                    const float alpha = std::round(Fade((p0 + p1) * 0.5f) * 205.0f);
                    if (alpha > 0.0f)
                        Line(p0, p1, WithAlpha(fort.color, alpha), s, false, 1.0f);
                }
            }
            if (locked)
            {
                const float fade = Fade(*locked);
                if (fade > 0.0f)
                {
                    const float r = s * 1.5f;
                    const glm::vec2 p = *locked;
                    const uint32_t color = WithAlpha(kLockedCannon, std::round(fade * 255.0f));
                    Tri(p + glm::vec2(0.0f, -r), p + glm::vec2(r, 0.0f), p + glm::vec2(0.0f, r), color);
                    Tri(p + glm::vec2(0.0f, -r), p + glm::vec2(0.0f, r), p + glm::vec2(-r, 0.0f), color);
                }
            }
        }
}

void Chart::AimMark()
{
    const float r = L_.s * 4.0f;
    const glm::vec2 top = aim_ + glm::vec2(0.0f, -r), bottom = aim_ + glm::vec2(0.0f, r);
    const glm::vec2 left = aim_ + glm::vec2(-r, 0.0f), right = aim_ + glm::vec2(r, 0.0f);
    Tri(top, right, bottom, kAim);
    Tri(top, bottom, left, kAim);
    Line(top, right, kAimOutline, L_.s, true, 1.0f);
    Line(right, bottom, kAimOutline, L_.s, true, 1.0f);
    Line(bottom, left, kAimOutline, L_.s, true, 1.0f);
    Line(left, top, kAimOutline, L_.s, true, 1.0f);
}

// The own ship's hull at the chart's base, turned by its heading against the board's axis, and a small light.
void Chart::OwnShip()
{
    const float s = L_.s;
    const float sn = std::sin(in_.ownAy), cs = std::cos(in_.ownAy);
    const float ax = in_.axis.x, az = in_.axis.y;
    const float ry = sn * az - cs * ax, fy = -(cs * az + sn * ax);
    const float rx = ax * sn + az * cs, fx = az * sn - ax * cs;
    std::vector<glm::vec2> hull;
    for (const auto &p : kHull)
        hull.push_back({(rx * p.x + fx * p.y) * s + L_.x0, (p.x * ry + p.y * fy) * s + clip_});
    hull = ClipOver(hull, clip_);
    const glm::vec2 centre(L_.x0, clip_);
    for (size_t i = 0; i < hull.size(); i++)
        Tri(centre, hull[i], hull[(i + 1) % hull.size()], kOwnShip);
    for (size_t i = 0; i < hull.size(); i++)
    {
        const glm::vec2 a = hull[i], b = hull[(i + 1) % hull.size()];
        if (std::abs(a.y - clip_) >= 0.01f || std::abs(b.y - clip_) >= 0.01f)
            Line(a, b, kBase, s * 1.25f, true, 1.5f);
    }
    const float r = s * 1.8f;
    for (int i = 4; i < 8; i++)
    {
        const float a0 = static_cast<float>(i) * std::numbers::pi_v<float> / 4.0f;
        const float a1 = static_cast<float>(i + 1) * std::numbers::pi_v<float> / 4.0f;
        Tri(centre, centre + glm::vec2(std::cos(a0), std::sin(a0)) * r,
            centre + glm::vec2(std::cos(a1), std::sin(a1)) * r, kLight);
    }
}

Output Chart::Run()
{
    const float s = L_.s;
    clip_ = L_.clipY;
    if (!(in_.screenW >= 1.0f && in_.screenH >= 1.0f) || !(in_.rangeChart > 0.0f) ||
        !(in_.halfZone > 0.001f && in_.halfZone < std::numbers::pi_v<float> / 2.0f) || !std::isfinite(in_.halfWidth))
        return {};
    const float range = RoundUpRange(in_.rangeChart);
    out_.textScale = in_.fontHeight >= 1 ? s * 12.0f / static_cast<float>(in_.fontHeight) : 0.0f;
    aim_ = World(in_.aim);

    AddArc(in_.rangeMax, kMaxRangeArc, s * 1.5f, true, true);
    AddArc(range, kGuide, s, false, true);
    for (float d = kBand; d < range; d += kBand)
        AddArc(d, kGuide, s, true, true);
    if (in_.rangeMin > 0.0f && in_.rangeMin < range)
        AddArc(in_.rangeMin, kMinRangeArc, s, true, false);

    const float ext = Extent(range);
    const glm::vec2 leftBase = Local(-in_.halfWidth, 0.0f), rightBase = Local(in_.halfWidth, 0.0f);
    std::vector<glm::vec2> wedge{leftBase};
    for (int i = 0; i <= 32; i++)
        wedge.push_back(AtAngle(range, static_cast<float>(i) * (ext * 2.0f / 32.0f) - ext));
    wedge.push_back(rightBase);
    wedge = ClipOver(wedge, clip_);
    if (wedge.size() < 3)
        return std::move(out_);

    for (size_t i = 0; i < wedge.size(); i++)
    {
        const Plane plane = EdgePlane(wedge[i], wedge[(i + 1) % wedge.size()]);
        if (plane.a * plane.a + plane.b * plane.b > 0.5f)
            planes_.push_back(plane);
    }
    innerRadius_ = in_.rangeMin > 0.0f ? Radius(in_.rangeMin) : 0.0f;

    Plate(wedge);
    for (size_t i = 1; i < wedge.size(); i++)
        Tri(glm::vec2(L_.x0, clip_), wedge[i - 1], wedge[i], kTint);
    for (const auto &arc : arcs_)
        DrawArc(arc);
    Line(leftBase, AtAngle(range, -ext), kGuide, s, true, 1.0f);
    Line(rightBase, AtAngle(range, ext), kGuide, s, true, 1.0f);
    Line(leftBase, rightBase, kBase, s * 1.5f, true, 1.0f);
    for (const auto &p : {leftBase, rightBase})
        Line(p + glm::vec2(0.0f, -s * 2.0f), p + glm::vec2(0.0f, s * 2.0f), kGuide, s, true, 1.0f);
    Ships();
    Forts();
    AimMark();
    OwnShip();
    for (const auto &arc : arcs_)
        if (arc.labelled && Alpha(arc.labelColor) != 0)
            out_.labels.push_back({arc.text, arc.label.x, arc.label.y - s * 6.0f, arc.labelColor});
    return std::move(out_);
}
} // namespace

float Compress(float metres)
{
    const float bands = std::floor(metres / kBand);
    const float shrink = std::pow(kBandShrink, bands);
    return (metres - bands * kBand) * shrink + (1.0f - shrink) * (kBand / (1.0f - kBandShrink));
}

float RoundUpRange(float metres)
{
    return std::ceil(metres / kBand) * kBand;
}

Layout MakeLayout(float width, float height, float hudScale, const std::optional<Rect> &dial,
                  const std::optional<glm::vec2> &chargePos, const std::optional<glm::vec2> &chargeSize)
{
    Layout L;
    L.s = std::min(width / 1920.0f, height / 1080.0f) * hudScale * 1.2f;
    L.x0 = width * 0.5f;
    L.clipY = height - L.s * 200.0f;
    L.dialHalfW = L.dialHalfH = L.s * 75.0f;
    if (dial && dial->left < dial->right && dial->top < dial->bottom)
    {
        L.dialHalfW = (dial->right - dial->left) * 0.34375f;
        L.dialHalfH = (dial->bottom - dial->top) * 0.34375f;
        L.clipY = (dial->top + dial->bottom) * 0.5f - L.dialHalfH - L.s * 4.0f;
    }
    else if (chargePos && chargeSize && chargeSize->x > 0.0f && chargeSize->y > 0.0f)
    {
        L.dialHalfW = chargeSize->x * 0.34375f;
        L.dialHalfH = chargeSize->y * 0.34375f;
        L.clipY = chargePos->y - L.dialHalfH - L.s * 4.0f;
    }
    L.pixelsPerMetre = L.s * 0.3f;
    L.originY = L.clipY + L.pixelsPerMetre * 20.0f;
    return L;
}

Output Build(const Input &in)
{
    return Chart(in).Run();
}

std::vector<std::vector<uint32_t>> FortClusters(const std::vector<glm::vec2> &cannons)
{
    std::vector<std::vector<uint32_t>> clusters;
    std::vector<bool> taken(cannons.size(), false);
    for (uint32_t start = 0; start < cannons.size(); start++)
    {
        if (taken[start])
            continue;
        taken[start] = true;
        auto &cluster = clusters.emplace_back(std::vector<uint32_t>{start});
        for (size_t k = 0; k < cluster.size(); k++)
            for (uint32_t j = 0; j < cannons.size(); j++)
            {
                const glm::vec2 d = cannons[j] - cannons[cluster[k]];
                if (!taken[j] && glm::dot(d, d) <= kFortClusterRadius * kFortClusterRadius)
                {
                    taken[j] = true;
                    cluster.push_back(j);
                }
            }
    }
    return clusters;
}
} // namespace storm::sea_ai::rangefinder
