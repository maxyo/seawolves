#include "storm/fx/shadow_model.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace storm::fx
{
namespace
{
float Snap(float value, float texel)
{
    return std::floor(value / texel + 0.5f) * texel;
}
// glm::orthoLH_ZO is the D3D matrix (the bytes of glm::mat4 are D3D's row-vector layout).
std::array<float, 16> Ortho(float cx, float cy, float half, float near_plane, float far_plane)
{
    return std::bit_cast<std::array<float, 16>>(
        glm::orthoLH_ZO(cx - half, cx + half, cy - half, cy + half, near_plane, far_plane));
}
} // namespace

SunShadowBudget SunShadowBudgetFor(ShadowQuality quality)
{
    // Budget per device class. Both layers are slices of one array texture
    // (the lit programs have one sampler unit for the sun), so the dynamic layer has the static one's size.
    switch (quality)
    {
    case ShadowQuality::Low:
        return {1024, true};
    case ShadowQuality::Soft:
        return {2048, false};
    default:
        return {};
    }
}

float SunShadowStrength(float sun_dir_y)
{
    return std::clamp(sun_dir_y * 8.0f, 0.0f, 1.0f);
}

std::array<float, 16> SunLayers::View(glm::vec3 origin) const
{
    // Light-space position of a caller's point p: basis * (p + origin) - anchor.
    const float tx = glm::dot(origin, right) - anchor[0], ty = glm::dot(origin, up) - anchor[1],
                tz = glm::dot(origin, forward) - anchor[2];
    return {right[0], up[0], forward[0], 0.0f, right[1], up[1], forward[1], 0.0f,
            right[2], up[2], forward[2], 0.0f, tx,       ty,    tz,         1.0f};
}

glm::vec2 SunLayers::Slant(glm::vec3 sun) const
{
    // Light space x, y per metre of z along the ray away from the sun: x' = x - slant.x * z projects along it.
    const glm::vec3 away = -sun;
    const float z = glm::dot(away, forward);
    return {glm::dot(away, right) / z, glm::dot(away, up) / z};
}

glm::vec2 SunLayers::DynamicSlant() const
{
    return glm::mix(Slant(still_sun[0]), Slant(still_sun[1]), blend);
}

namespace
{
// An orthographic projection after the slant x -= s.x * z, y -= s.y * z (z from the anchor's plane).
std::array<float, 16> Slanted(glm::vec2 slant, std::array<float, 16> ortho)
{
    // Row-vector convention: clip = l * ortho; the slant adds -s * z (row 2) to x and y before it.
    std::array<float, 16> out = ortho;
    for (int c = 0; c < 4; ++c)
        out[8 + c] = ortho[8 + c] - slant[0] * ortho[c] - slant[1] * ortho[4 + c];
    return out;
}
} // namespace

std::array<float, 16> SunLayers::StaticProjection() const
{
    return Ortho(0.0f, 0.0f, static_half, near_plane, far_plane);
}

std::array<float, 16> SunLayers::StillProjection(int slot) const
{
    return Slanted(Slant(still_sun[slot]), Ortho(0.0f, 0.0f, static_half, near_plane, far_plane));
}

std::array<float, 16> SunLayers::FarProjection(int slot) const
{
    return Slanted(Slant(still_sun[slot]), Ortho(0.0f, 0.0f, far_half, near_plane, far_plane));
}

float SunLayers::FarFromStatic() const
{
    return far_half > 0.0f ? static_half / far_half : 0.0f;
}

std::array<float, 16> SunLayers::DynamicProjection() const
{
    return Slanted(DynamicSlant(), Ortho(dynamic_center[0] - anchor[0], dynamic_center[1] - anchor[1], dynamic_half,
                                         near_plane, far_plane));
}

glm::vec3 SunLayers::StaticCoord(glm::vec3 world) const
{
    const float x = glm::dot(world, right) - anchor[0], y = glm::dot(world, up) - anchor[1],
                z = glm::dot(world, forward) - anchor[2];
    return {0.5f + 0.5f * x / static_half, 0.5f - 0.5f * y / static_half, (z - near_plane) / (far_plane - near_plane)};
}

glm::vec2 SunLayers::UvSlant(glm::vec2 slant) const
{
    // z = (depth - 0.5) * range: the anchor's plane is the depth range's middle.
    const float k = 0.5f * (far_plane - near_plane) / static_half;
    return {-slant[0] * k, slant[1] * k};
}

glm::vec3 SunLayers::StillCoord(glm::vec3 world, int slot) const
{
    const glm::vec3 c = StaticCoord(world);
    const glm::vec2 uv = glm::vec2(c) + (c[2] - 0.5f) * UvSlant(Slant(still_sun[slot]));
    return {uv[0], uv[1], c[2]};
}

glm::vec3 SunLayers::DynamicFromStatic() const
{
    const float k = static_half / dynamic_half;
    const float dx = (dynamic_center[0] - anchor[0]) / dynamic_half,
                dy = (dynamic_center[1] - anchor[1]) / dynamic_half;
    return {k, 0.5f * (1.0f - k) - 0.5f * dx, 0.5f * (1.0f - k) + 0.5f * dy};
}

glm::vec3 SunLayers::DynamicLight(glm::vec3 world) const
{
    const glm::vec2 s = DynamicSlant();
    const float z = glm::dot(world, forward) - anchor[2];
    return {glm::dot(world, right) - s[0] * z, glm::dot(world, up) - s[1] * z, glm::dot(world, forward)};
}

void SunLayerTracker::Rebuild(glm::vec3 basis_sun, glm::vec3 slot_sun, glm::vec3 focus)
{
    SunLayers &s = drawn_;
    s.forward = glm::normalize(-basis_sun);
    s.right = glm::normalize(glm::cross(
        std::fabs(s.forward[1]) > 0.99f ? glm::vec3{0.0f, 0.0f, 1.0f} : glm::vec3{0.0f, 1.0f, 0.0f}, s.forward));
    s.up = glm::cross(s.forward, s.right);
    s.anchor = {Snap(glm::dot(focus, s.right), s.static_texel), Snap(glm::dot(focus, s.up), s.static_texel),
                glm::dot(focus, s.forward)};
    s.still_sun = {slot_sun, slot_sun};
    newest_ = 0;
    both_ = false;
}

glm::vec3 SunLayerTracker::Shown() const
{
    return glm::normalize(glm::mix(drawn_.still_sun[0], drawn_.still_sun[1], drawn_.blend));
}

SunLayerTracker::Frame SunLayerTracker::Advance(glm::vec3 sun, glm::vec3 focus, int size, float radius,
                                                float far_radius, SunStill still)
{
    Frame frame;
    // The step is a fraction of a degree: a direction a little off unit length must not read as one.
    sun = glm::normalize(sun);
    const float step = glm::radians(kSunStepDegrees);
    // The chord, not acos of the dot: float acos cannot tell angles under about 0.02 degrees apart.
    const auto apart = [](glm::vec3 a, glm::vec3 b) {
        return 2.0f * std::asin(std::min(0.5f * glm::length(a - b), 1.0f));
    };
    const float far_half = far_radius > radius ? far_radius + kSunStaticBand : 0.0f;
    SunLayers &s = drawn_;
    const bool jump = valid_ && apart(sun, last_sun_) > step;
    last_sun_ = sun;
    if (!valid_ || s.size != size || s.dynamic_half != radius || s.far_half != far_half || still_ != still)
    {
        s.size = size;
        s.static_half = radius + kSunStaticBand;
        s.dynamic_half = radius;
        s.far_half = far_half;
        s.static_texel = 2.0f * s.static_half / static_cast<float>(std::max(size, 1));
        s.dynamic_texel = 2.0f * s.dynamic_half / static_cast<float>(std::max(size, 1));
        // The depth range holds the region (or the far layer's) wherever the band lets it go, and the casters
        // towards the sun; as far on the other side, so the anchor's plane is its middle.
        const float reach = std::max(s.static_half, far_half) + kSunCasterReach;
        s.near_plane = -reach;
        s.far_plane = reach;
        s.pair = false;
        still_ = still;
        valid_ = true;
        Rebuild(sun, sun, focus);
        frame.redraw = Redraw::First;
        frame.slot = 0;
    }
    else if (still != SunStill::Blend)
    {
        // Along the sun every frame: drawn so (EveryFrame) or with nothing to draw (None).
        Rebuild(sun, sun, focus);
        if (still == SunStill::EveryFrame)
        {
            frame.redraw = Redraw::Frame;
            frame.slot = 0;
        }
    }
    else if (jump)
    {
        Rebuild(sun, sun, focus);
        frame.redraw = Redraw::Jump;
        frame.slot = 0;
    }
    else
    {
        const glm::vec3 shown = Shown();
        const float d[3] = {glm::dot(focus, s.right) - s.anchor[0], glm::dot(focus, s.up) - s.anchor[1],
                            glm::dot(focus, s.forward) - s.anchor[2]};
        if (std::max({std::fabs(d[0]), std::fabs(d[1]), std::fabs(d[2])}) > kSunStaticBand)
        {
            Rebuild(shown, shown, focus);
            frame.redraw = Redraw::Band;
            frame.slot = 0;
        }
        else if (apart(shown, -s.forward) > glm::radians(kSunTurnDegrees))
        {
            Rebuild(shown, shown, focus);
            frame.redraw = Redraw::Turn;
            frame.slot = 0;
        }
        else if (apart(sun, s.still_sun[size_t(newest_)]) >= step)
        {
            if (!s.pair)
            {
                // A new slot voids the old texture: slot 0 again, along what is shown; the next frame steps.
                s.pair = true;
                Rebuild(shown, shown, focus);
                frame.redraw = Redraw::Pair;
                frame.slot = 0;
            }
            else
            {
                newest_ = 1 - newest_;
                s.still_sun[size_t(newest_)] = sun;
                both_ = true;
                frame.redraw = Redraw::Sun;
                frame.slot = newest_;
            }
        }
    }
    // The newest slot's weight: the sun's way past its direction, one step to full; alone without the other.
    const float w = both_ ? std::clamp(apart(sun, s.still_sun[size_t(newest_)]) / step, 0.0f, 1.0f) : 1.0f;
    s.blend = newest_ == 1 ? w : 1.0f - w;
    s.dynamic_center = {Snap(glm::dot(focus, s.right), s.dynamic_texel), Snap(glm::dot(focus, s.up), s.dynamic_texel)};
    frame.layers = s;
    return frame;
}

std::array<float, 16> SunPlace::View(glm::vec3 origin) const
{
    const float tx = glm::dot(origin, right) - center[0], ty = glm::dot(origin, up) - center[1],
                tz = glm::dot(origin, forward) - near_plane;
    return {right[0], up[0], forward[0], 0.0f, right[1], up[1], forward[1], 0.0f,
            right[2], up[2], forward[2], 0.0f, tx,       ty,    tz,         1.0f};
}

std::array<float, 16> SunPlace::Projection() const
{
    const float depth = far_plane - near_plane;
    return {1.0f / half[0], 0.0f, 0.0f,         0.0f, 0.0f, 1.0f / half[1], 0.0f, 0.0f,
            0.0f,           0.0f, 1.0f / depth, 0.0f, 0.0f, 0.0f,           0.0f, 1.0f};
}

glm::vec3 SunPlace::Coord(glm::vec3 world) const
{
    return {0.5f + 0.5f * (glm::dot(world, right) - center[0]) / half[0],
            0.5f - 0.5f * (glm::dot(world, up) - center[1]) / half[1],
            (glm::dot(world, forward) - near_plane) / (far_plane - near_plane)};
}

bool SunPlace::Reaches(glm::vec3 center_world, float radius) const
{
    const float x = glm::dot(center_world, right) - center[0], y = glm::dot(center_world, up) - center[1],
                z = glm::dot(center_world, forward);
    return std::fabs(x) <= half[0] + radius && std::fabs(y) <= half[1] + radius && z >= near_plane - radius &&
           z <= far_plane + radius;
}

SunPlace ComputeSunPlace(glm::vec3 sun, std::span<const glm::vec3> ground, float reach, int size)
{
    SunPlace place;
    place.size = size;
    place.sun = sun;
    place.forward = glm::normalize(-sun);
    place.right = glm::normalize(
        glm::cross(std::fabs(place.forward[1]) > 0.99f ? glm::vec3{0.0f, 0.0f, 1.0f} : glm::vec3{0.0f, 1.0f, 0.0f},
                   place.forward));
    place.up = glm::cross(place.forward, place.right);
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (const glm::vec3 &p : ground)
    {
        const float l[3] = {glm::dot(p, place.right), glm::dot(p, place.up), glm::dot(p, place.forward)};
        for (int k = 0; k < 3; ++k)
        {
            lo[k] = std::min(lo[k], l[k]);
            hi[k] = std::max(hi[k], l[k]);
        }
    }
    if (ground.empty())
        lo[0] = lo[1] = lo[2] = hi[0] = hi[1] = hi[2] = 0.0f;
    // A margin of a metre and four texels: the texels' own footprint, their offset off the surface, the filter.
    for (int k = 0; k < 2; ++k)
    {
        const float span = std::max(hi[k] - lo[k], 1.0f);
        place.center[k] = 0.5f * (lo[k] + hi[k]);
        place.half[k] = (0.5f * span + 1.0f) * (1.0f + 8.0f / static_cast<float>(std::max(size, 16)));
        place.texel[k] = 2.0f * place.half[k] / static_cast<float>(std::max(size, 1));
    }
    place.near_plane = lo[2] - reach;
    place.far_plane = hi[2] + 2.0f;
    return place;
}

} // namespace storm::fx
