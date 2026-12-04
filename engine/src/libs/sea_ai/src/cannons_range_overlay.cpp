#include "cannons_range_overlay.h"

#include "ai_ship.h"
#include "file_service.h"
#include "math_inlines.h"
#include "sea_base.h"
#include "weather_base.h"

#include <spdlog/spdlog.h>

#include <limits>
#include <memory>
#include <vector>

namespace storm::sea_ai
{
namespace
{
constexpr float kBroadside = 0.4799655f; // a zone wider than 55 degrees gets a centre line
constexpr float kLift = 0.15f;           // the lines ride this far over the waves
// The lines follow the waves at points this far apart: an 8 m chord dipped under the crests between its ends and
// cut the label strokes (CL draws on the calm plane inside the sea's shader, never under a wave).
constexpr float kPiece = 2.0f;
constexpr glm::vec3 kPaper(0.90f, 0.85f, 0.72f);

struct Vertex
{
    glm::vec3 pos;
    uint32_t color;
};

uint32_t Argb(const glm::vec3 &rgb, float alpha)
{
    const auto c = [](float x) { return static_cast<uint32_t>(std::lround(std::clamp(x, 0.0f, 1.0f) * 255.0f)); };
    return (c(alpha) << 24) | (c(rgb.r) << 16) | (c(rgb.g) << 8) | c(rgb.b);
}

// How lines on the water are stroked.
struct StrokeStyle
{
    float pixels;         // half width on screen
    float horizonWidth;   // the share of the width left at the horizon
    float horizonOpacity; // the share of the opacity left at the horizon
    float innerFade;      // metres along the axis over which lines fade in from the origin, 0 for none
    // Far away a stroke is held between these widths in metres; `sharp` mixes in the on-screen width (1 = only it).
    float minWorld = 0.0f, maxWorld = std::numeric_limits<float>::infinity(), sharp = 1.0f;
};

StrokeStyle SectorStyle(const CannonSectorSettings &s)
{
    return {std::max(s.line_width + s.line_softness * 1.5f, 1.5f), s.horizon_width_factor, s.horizon_opacity_factor,
            s.inner_fade_distance};
}

// Soft lines on the water, a few pixels wide wherever they are, fading towards the horizon (and near the ship).
class Strokes
{
  public:
    Strokes(const StrokeStyle &style, const glm::vec3 &rgb, float alpha, const glm::vec2 &origin, const glm::vec2 &axis)
        : style_(style), rgb_(rgb), alpha_(alpha), origin_(origin), axis_(axis)
    {
        AIHelper::pRS->GetCamera(camera_, cameraAng_, fov_);
        const POINT screen = AIHelper::pRS->GetScreenSize();
        pixel_ = 2.0f * tanf(fov_ * 0.5f) / static_cast<float>(std::max<long>(screen.x, 1));
        if (const auto eid = core.GetEntityId("sea"))
            sea_ = static_cast<SEA_BASE *>(core.GetEntityPointer(eid));
    }

    // A straight piece of line on the water, of `alpha` (times the overlay's).
    void Line(const glm::vec2 &a, const glm::vec2 &b, float alpha)
    {
        const float length = glm::length(b - a);
        const int pieces = std::max(1, static_cast<int>(std::ceil(length / kPiece)));
        for (int i = 0; i < pieces; i++)
            Piece(glm::mix(a, b, static_cast<float>(i) / pieces), glm::mix(a, b, static_cast<float>(i + 1) / pieces),
                  alpha);
    }

    // An arc about `centre` from azimuth `from` to `to`.
    void Arc(const glm::vec2 &centre, float radius, float from, float to, float alpha)
    {
        const int pieces = std::max(1, static_cast<int>(std::ceil((to - from) * radius / kPiece)));
        const auto at = [&](float a) { return centre + radius * glm::vec2(sinf(a), cosf(a)); };
        for (int i = 0; i < pieces; i++)
            Piece(at(from + (to - from) * i / pieces), at(from + (to - from) * (i + 1) / pieces), alpha);
    }

    void Draw()
    {
        if (vertices_.empty())
            return;
        AIHelper::pRS->SetTransform(D3DTS_WORLD, storm::math::d3dMatrix(glm::mat4(1.0f)));
        AIHelper::pRS->DrawPrimitiveUP(D3DPT_TRIANGLELIST, D3DFVF_XYZ | D3DFVF_DIFFUSE,
                                       static_cast<uint32_t>(vertices_.size() / 3), vertices_.data(), sizeof(Vertex),
                                       "CannonsRange");
        vertices_.clear();
    }

  private:
    struct Point
    {
        glm::vec3 pos;
        float halfWidth;
        float alpha;
    };

    Point At(const glm::vec2 &p, float alpha) const
    {
        const float y = sea_ ? sea_->WaveXZ(p.x, p.y) + kLift : kLift;
        const glm::vec3 pos(p.x, y, p.y);
        const glm::vec3 ray = pos - camera_;
        const float distance = std::max(glm::length(ray), 0.01f);
        const float persp = Smoothstep(0.035f, 0.20f, std::abs(ray.y) / distance);
        const float radius = style_.pixels * (style_.horizonWidth + (1.0f - style_.horizonWidth) * persp);
        const float onScreen = 1.5f * radius * pixel_ * distance;
        const float far = std::clamp(onScreen, style_.minWorld, std::max(style_.minWorld, style_.maxWorld));
        const float along = glm::dot(p - origin_, axis_);
        const float innerFade = style_.innerFade > 0.0f ? Smoothstep(0.0f, style_.innerFade, along) : 1.0f;
        const float horizon = style_.horizonOpacity + (1.0f - style_.horizonOpacity) * persp;
        return {pos, far + (onScreen - far) * style_.sharp, alpha * alpha_ * innerFade * horizon};
    }

    // A piece as a strip three vertices across, full in the middle and clear at the edges, turned to face the camera:
    // lying flat, a line across the view of a low camera would be under a pixel thin.
    void Piece(const glm::vec2 &a, const glm::vec2 &b, float alpha)
    {
        const glm::vec2 d = b - a;
        if (glm::dot(d, d) < 1e-8f)
            return;
        const Point pa = At(a, alpha), pb = At(b, alpha);
        const glm::vec3 across = glm::cross(pb.pos - pa.pos, (pa.pos + pb.pos) * 0.5f - camera_);
        if (glm::dot(across, across) < 1e-12f)
            return;
        const glm::vec3 n = glm::normalize(across);
        const glm::vec3 na = n * pa.halfWidth, nb = n * pb.halfWidth;
        const uint32_t ca = Argb(rgb_, pa.alpha), cb = Argb(rgb_, pb.alpha);
        const uint32_t ea = ca & 0x00FFFFFF, eb = cb & 0x00FFFFFF;
        for (const float side : {-1.0f, 1.0f})
        {
            const glm::vec3 oa = pa.pos + side * na, ob = pb.pos + side * nb;
            vertices_.push_back({pa.pos, ca});
            vertices_.push_back({oa, ea});
            vertices_.push_back({pb.pos, cb});
            vertices_.push_back({pb.pos, cb});
            vertices_.push_back({oa, ea});
            vertices_.push_back({ob, eb});
        }
    }

    StrokeStyle style_;
    glm::vec3 rgb_;
    float alpha_;
    glm::vec2 origin_, axis_;
    glm::vec3 camera_{}, cameraAng_{};
    float fov_ = 1.0f;
    float pixel_ = 0.001f;
    SEA_BASE *sea_ = nullptr;
    std::vector<Vertex> vertices_;
};

float NightNow()
{
    const auto eid = core.GetEntityId("weather");
    auto *weather = eid ? static_cast<WEATHER_BASE *>(core.GetEntityPointer(eid)) : nullptr;
    return weather ? NightAmount(weather->GetFloat(whf_time_counter)) : 0.0f;
}

void DrawSector(const CannonSectorSettings &s, const glm::vec2 &origin, float halfWidth, const glm::vec2 &u,
                float range, float half, const glm::vec3 &rgb, float alpha)
{
    Strokes strokes(SectorStyle(s), rgb, alpha * s.opacity, origin, u);
    const glm::vec2 across(-u.y, u.x);
    const float period = s.dash_length + s.dash_gap;
    const float axisAy = atan2f(u.x, u.y);
    const auto dashed = [&](const glm::vec2 &from, const glm::vec2 &dir, float a, float b, float centre, float k) {
        ForEachDash(a, b, s.dash_length, period, centre,
                    [&](float x, float y) { strokes.Line(from + dir * x, from + dir * y, k); });
    };

    // sides from the board's ends to the range, and the board's line
    const float sideLength =
        std::max(0.0f, sqrtf(std::max(0.0f, range * range - SQR(halfWidth * cosf(half)))) - halfWidth * sinf(half));
    for (const float side : {-1.0f, 1.0f})
    {
        const float a = axisAy - side * half;
        dashed(origin + side * halfWidth * across, glm::vec2(sinf(a), cosf(a)), 0.0f, sideLength, s.dash_length * 0.5f,
               0.65f);
    }
    if (halfWidth > 0.0f)
        dashed(origin, across, -halfWidth, halfWidth, 0.0f, 0.65f);

    // the range limit, solid
    const float limitHalf = half + asinf(std::clamp(halfWidth * cosf(half) / range, 0.0f, 1.0f));
    strokes.Arc(origin, range, axisAy - limitHalf, axisAy + limitHalf, 1.0f);

    // range arcs with their distances, fading before the limit
    const float spacing = std::max(std::round(s.arc_spacing), 10.0f);
    std::vector<std::pair<float, float>> labels; // distance, half length along the axis
    for (float r = spacing; r <= range && r <= 999800.0f; r += spacing)
    {
        const float fade = Smoothstep(5.0f, std::max(s.arc_fade_before_limit, 5.0f), range - r);
        const float k = s.transverse_opacity * fade;
        if (k <= 0.0f)
            continue;
        const int metres = static_cast<int>(r);
        const float labelHalf = LabelWidthUnits(metres) * s.number_scale * 0.5f;
        const float gap = labelHalf + s.number_padding;
        const float arcHalf = half + asinf(std::clamp(halfWidth * cosf(half) / r, 0.0f, 1.0f));
        const float end = arcHalf * r - period;
        ForEachDash(-end, end, s.dash_length, period, 0.0f, [&](float a, float b) {
            for (const auto &[x, y] : {std::pair{a, std::min(b, -gap)}, std::pair{std::max(a, gap), b}})
                if (y > x)
                    strokes.Arc(origin, r, axisAy + x / r, axisAy + y / r, k);
        });
        // the label, upright to a reader on the ship looking out along the board
        const glm::vec2 centre = origin + u * r;
        const glm::vec2 right(u.y, -u.x);
        ForEachLabelStroke(metres, [&](float x0, float y0, float x1, float y1) {
            strokes.Line(centre + (right * x0 + u * y0) * s.number_scale,
                         centre + (right * x1 + u * y1) * s.number_scale, k);
        });
        labels.emplace_back(r, 2.5f * s.number_scale + s.number_padding);
    }

    // a broadside's centre line, broken under the labels
    if (half > kBroadside)
        ForEachDash(0.0f, range, s.dash_length, period, s.dash_length * 0.5f, [&](float a, float b) {
            for (const auto &[r, gap] : labels)
                if (b > r - gap && a < r + gap)
                {
                    if (a < r - gap)
                        strokes.Line(origin + u * a, origin + u * (r - gap), 1.0f);
                    if (b > r + gap)
                        strokes.Line(origin + u * (r + gap), origin + u * b, 1.0f);
                    return;
                }
            strokes.Line(origin + u * a, origin + u * b, 1.0f);
        });
    strokes.Draw();
}

glm::vec3 Paper(const std::array<float, 4> &tint)
{
    return glm::mix(kPaper, glm::vec3(tint[0], tint[1], tint[2]), 0.65f);
}
} // namespace

const CannonSectorSettings &SectorSettings()
{
    static const CannonSectorSettings settings = [] {
        constexpr const char *file = "resource\\ini\\cannon_sector_settings.json";
        if (!fio->_FileOrDirectoryExists(file))
        {
            spdlog::info("Cannon range: no {}; the overlay takes its defaults", file);
            return CannonSectorSettings{};
        }
        char *data = nullptr;
        uint32_t size = 0;
        if (!fio->LoadFile(file, &data, &size))
        {
            spdlog::error("Cannon range: {} cannot be read; the overlay takes its defaults", file);
            return CannonSectorSettings{};
        }
        const std::unique_ptr<char[]> owned(data);
        std::string error;
        auto parsed = ParseCannonSectorSettings(std::string_view(data, size), error);
        if (!parsed)
        {
            spdlog::error("Cannon range: {}: {}; the overlay takes its defaults", file, error);
            return CannonSectorSettings{};
        }
        return *parsed;
    }();
    return settings;
}

void DrawCannonSectors(AIShipCannonController &controller, float seconds)
{
    const auto &range = AIShipCannonController::cannonsRange;
    const auto &s = SectorSettings();
    if (!range.Shown() || s.opacity <= 0.0f)
        return;
    // first-person views draw none (the aiming camera has its walls)
    if (const char *camera = AIHelper::pASeaCameras->GetAttribute("Camera"))
        if (storm::iEquals(camera, "SeaDeckCamera") || storm::iEquals(camera, "SeaFireCamera"))
            return;

    glm::mat4 view;
    AIHelper::pRS->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(view));
    storm::math::invertRigid(view);
    glm::vec2 forward(storm::math::vz(view).x, storm::math::vz(view).z);
    if (glm::dot(forward, forward) < 1e-6f)
        forward = glm::vec2(storm::math::vy(view).x, storm::math::vy(view).z);
    forward = glm::normalize(forward);

    // the two boards nearest the view, within the hidden angle, showing as they turn to the full angle
    const float cosFull = cosf(s.sector_full_angle * 0.017453292f);
    const float cosHidden = cosf(s.sector_hidden_angle * 0.017453292f);
    struct Pick
    {
        const AIShipCannonController::AISHIP_BORT *bort = nullptr;
        float dot = -2.0f;
    } best[2];
    for (const auto &bort : controller.Borts())
    {
        if (bort.aCannons.empty() || bort.isBortDamaged() || !std::isfinite(bort.fMaxFireDistance) ||
            bort.fMaxFireDistance <= 0.0f)
            continue;
        const glm::vec2 axis = glm::normalize(glm::vec2(bort.vDirection.x, bort.vDirection.z));
        const float d = glm::dot(axis, forward);
        if (d <= cosHidden)
            continue;
        if (d > best[0].dot)
        {
            best[1] = best[0];
            best[0] = {&bort, d};
        }
        else if (d > best[1].dot)
            best[1] = {&bort, d};
    }
    const float dayNight =
        s.day_opacity_multiplier + (s.night_opacity_multiplier - s.day_opacity_multiplier) * NightNow();
    for (const auto &pick : best)
    {
        if (!pick.bort)
            continue;
        const auto &bort = *pick.bort;
        const auto tint = range.BoardColor(s, bort.isCharged(), seconds);
        const float alpha = std::clamp(tint[3] * dayNight, 0.0f, 1.0f) * Smoothstep(cosHidden, cosFull, pick.dot);
        if (alpha <= 0.0f)
            continue;
        glm::vec3 origin;
        float halfWidth;
        controller.BoardBase(bort, origin, halfWidth);
        DrawSector(s, glm::vec2(origin.x, origin.z), halfWidth,
                   glm::normalize(glm::vec2(bort.vDirection.x, bort.vDirection.z)), bort.fMaxFireDistance,
                   bort.fFireZone * 0.5f, Paper(tint), alpha);
    }
}

void DrawTargetArc(AIShip &own, const AIShip &target)
{
    const auto &marker = SectorSettings().target_marker;
    if (!marker || !own.isMainCharacter() || own.isDead() || target.isDead())
        return;
    const auto &m = *marker;
    const glm::vec3 p = target.GetPos(), o = own.GetPos(), box = target.GetBoxsize();
    const auto arc = TargetArcFor(m, glm::vec2(o.x, o.z), glm::vec2(p.x, p.z), target.GetAng().y, box.x, box.z);
    if (!arc)
        return;
    const float dayNight =
        m.day_opacity_multiplier + (m.night_opacity_multiplier - m.day_opacity_multiplier) * NightNow();
    const float alpha = std::clamp(m.opacity * m.ready_color[3] * dayNight, 0.0f, 1.0f);
    if (alpha <= 0.0f)
        return;
    const float halfPixels = 0.5f * std::max(m.line_width * m.stroke_scale, m.minimum_pixels) +
                             0.5f * std::max(m.line_softness * m.softness_scale * m.stroke_scale, 1.0f);
    const StrokeStyle style{halfPixels / 1.5f,
                            1.0f,
                            m.horizon_opacity,
                            0.0f,
                            m.minimum_stroke * m.stroke_scale,
                            arc->widest * m.maximum_stroke_ratio * m.stroke_scale,
                            arc->sharp};
    Strokes strokes(style, glm::vec3(m.ready_color[0], m.ready_color[1], m.ready_color[2]), alpha, arc->centre,
                    arc->toward);
    const int pieces = std::max(2, static_cast<int>(std::ceil(2.0f * arc->half * arc->radius / kPiece)));
    for (int i = 0; i < pieces; i++)
        strokes.Line(arc->At(-1.0f + 2.0f * i / pieces), arc->At(-1.0f + 2.0f * (i + 1) / pieces), 1.0f);
    // ticks along the arc, pointing away from its centre
    const float tick = arc->widest * m.tick_length;
    for (int i = 0; i < arc->ticks; i++)
    {
        const glm::vec2 a = arc->At(-1.0f + 2.0f * (i + 1) / (arc->ticks + 1));
        strokes.Line(a, a + glm::normalize(a - arc->centre) * tick, 1.0f);
    }
    strokes.Draw();
}

void DrawAimWalls(AIShipCannonController &controller, const AIShipCannonController::AISHIP_BORT &bort)
{
    const auto &s = SectorSettings();
    const float half = bort.fFireZone * 0.5f;
    if (!AIShipCannonController::cannonsRange.enabled || s.opacity <= 0.0f || !(half > 0.001f))
        return;
    glm::vec3 camera, cameraAng;
    float fov;
    AIHelper::pRS->GetCamera(camera, cameraAng, fov);
    glm::vec3 o;
    float w;
    controller.BoardBase(bort, o, w);
    const glm::vec2 axis = glm::normalize(glm::vec2(bort.vDirection.x, bort.vDirection.z));
    const float theta = atan2f(axis.x, axis.y);
    const float range = std::max(bort.fMaxFireDistance, 25.0f);
    const float length = std::max(0.0f, sqrtf(std::max(0.0f, range * range - SQR(w * cosf(half)))) - w * sinf(half));
    const glm::vec2 n(axis.y, -axis.x);
    const glm::vec2 origin(o.x, o.z);

    // the walls show as the view turns past 80% of the bearing of the edge it turns to
    const float dy = std::remainder(cameraAng.y - theta, 2.0f * PI);
    const float side = dy < 0.0f ? 1.0f : -1.0f;
    const glm::vec2 end =
        origin - side * w * n + length * glm::vec2(sinf(theta - side * half), cosf(theta - side * half));
    const float phi =
        std::max(std::abs(std::remainder(atan2f(end.x - camera.x, end.y - camera.z) - theta, 2.0f * PI)), 0.001f);
    const float t = std::clamp((std::abs(dy) - 0.8f * phi) * 5.0f / phi, 0.0f, 1.0f);
    const float k = t * t * (3.0f - 2.0f * t);
    if (k <= 0.0f)
        return;
    const auto &tint = bort.isCharged() ? s.ready_color : s.reloading_color;
    const glm::vec3 rgb(tint[0], tint[1], tint[2]);
    const float alpha = k * 0.162f * s.opacity;

    // each wall: soft along its length (in over 2.5%, out over the last 20%) and its height (in 2.5%, out 25%)
    static constexpr float kU[] = {0.0f, 0.025f, 0.8f, 1.0f}, kUa[] = {0.0f, 1.0f, 1.0f, 0.0f};
    static constexpr float kV[] = {0.0f, 0.025f, 0.75f, 1.0f}, kVa[] = {0.0f, 1.0f, 1.0f, 0.0f};
    std::vector<Vertex> vertices;
    for (const float wall : {-1.0f, 1.0f})
    {
        const glm::vec2 start = origin + wall * w * n;
        const float a = theta + wall * half;
        const glm::vec2 dir(sinf(a), cosf(a));
        const auto vertex = [&](int i, int j) {
            const glm::vec2 p = start + dir * (length * kU[i]);
            return Vertex{glm::vec3(p.x, -3.5f + 13.5f * kV[j], p.y), Argb(rgb, alpha * kUa[i] * kVa[j])};
        };
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++)
            {
                const Vertex v00 = vertex(i, j), v10 = vertex(i + 1, j), v01 = vertex(i, j + 1),
                             v11 = vertex(i + 1, j + 1);
                vertices.insert(vertices.end(), {v00, v10, v11, v00, v11, v01});
            }
    }
    AIHelper::pRS->SetTransform(D3DTS_WORLD, storm::math::d3dMatrix(glm::mat4(1.0f)));
    AIHelper::pRS->DrawPrimitiveUP(D3DPT_TRIANGLELIST, D3DFVF_XYZ | D3DFVF_DIFFUSE,
                                   static_cast<uint32_t>(vertices.size() / 3), vertices.data(), sizeof(Vertex),
                                   "CannonAimWalls");
}
} // namespace storm::sea_ai
