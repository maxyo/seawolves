#pragma once

// AI_MESSAGE_CANNONS_RANGE: the outlines of the player's fire zones on the sea, as the newer game's engine draws them
// with resource/INI/cannon_sector_settings.json: the board the camera looks along shows dashed sides, a solid range
// limit and dashed range arcs with their distances; a reloading board blinks in the reloading tint. The message's
// first three colours only switch it on; of the fourth only the alpha counts (the blink's height). The file's
// target_marker block adds an arc on the water before the ship the outside camera's guns are locked on.

#include "storm_glm.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace storm::sea_ai
{
// The arc before a locked ship: its chord spans the ship's beam (scaled and held between the sizes, in metres), bent
// by minimum_bend_angle seen broadside-on and by end_angle seen bow- or stern-on, end_gap metres short of the hull.
struct TargetMarkerSettings
{
    float ship_size_scale = 0.6f;
    float minimum_size = 18.0f;
    float maximum_size = 40.0f;
    float width_scale = 0.84f;
    float end_width = 0.8f;
    float minimum_bend_angle = 110.5f; // degrees
    float end_angle = 140.0f;
    float tick_count = 8.0f;
    float tick_length = 0.18f; // of the widest arc's radius
    float end_gap = 20.1f;
    float line_width = 2.0f;    // pixels
    float line_softness = 2.0f; // pixels
    float softness_scale = 1.2f;
    float minimum_pixels = 2.05f;
    float minimum_stroke = 0.15f;       // metres, far away
    float maximum_stroke_ratio = 0.05f; // of the widest arc's radius, far away
    float stroke_scale = 1.0f;
    float opacity = 0.6f;
    float horizon_opacity = 0.6f;
    float day_opacity_multiplier = 4.0f;
    float night_opacity_multiplier = 0.05f;
    std::array<float, 4> ready_color{0.978f, 0.739f, 0.343f, 1.0f};
};

struct CannonSectorSettings
{
    float opacity = 1.0f;
    float inner_fade_distance = 20.0f;
    float number_padding = 13.5f;
    float arc_fade_before_limit = 80.0f;
    float horizon_opacity_factor = 0.2f;
    float line_width = 1.0f;    // pixels
    float line_softness = 1.0f; // pixels
    float horizon_width_factor = 0.6f;
    float dash_length = 6.72f; // metres
    float dash_gap = 5.28f;
    float arc_spacing = 200.0f;
    float number_scale = 1.5f;       // metres per digit unit
    float sector_full_angle = 35.0f; // degrees
    float sector_hidden_angle = 55.0f;
    std::array<float, 4> reloading_color{0.64f, 0.0f, 0.07f, 0.39f};
    std::array<float, 4> ready_color{0.86f, 0.78f, 0.588f, 0.39f};
    float transverse_opacity = 1.0f;
    float day_opacity_multiplier = 2.0f;
    float night_opacity_multiplier = 0.4f;
    std::optional<TargetMarkerSettings> target_marker; // drawn only for a file that has the block
};

// The file's settings; a key it leaves out keeps the default, a value out of its range fails the file.
std::optional<CannonSectorSettings> ParseCannonSectorSettings(std::string_view text, std::string &error);

struct CannonsRange
{
    uint32_t gate[3]{};      // the message's first three colours: any non-zero shows the overlay
    uint32_t blinkColor = 0; // the fourth: its alpha is the reloading blink's height
    float riseSeconds = 0.0f, fallSeconds = 0.0f;
    bool enabled = false;

    [[nodiscard]] bool Shown() const
    {
        return enabled && (gate[0] | gate[1] | gate[2]) != 0;
    }

    // The blink's level (0..1) after `seconds` of blinking: up over the rise, down over the fall, smoothed.
    [[nodiscard]] float Blink(float seconds) const
    {
        const float up = std::max(riseSeconds, 0.01f), down = std::max(fallSeconds, 0.01f);
        const float phase = std::fmod(std::max(seconds, 0.0f), up + down);
        const float k = std::clamp(phase < up ? phase / up : 1.0f - (phase - up) / down, 0.0f, 1.0f);
        return k * k * (3.0f - 2.0f * k);
    }

    // A board's tint (rgba 0..1): the ready colour, or the reloading one at the blink's alpha.
    [[nodiscard]] std::array<float, 4> BoardColor(const CannonSectorSettings &s, bool charged, float seconds) const
    {
        if (charged)
            return s.ready_color;
        auto c = s.reloading_color;
        c[3] = c[3] * static_cast<float>(blinkColor >> 24) * 0.010055305f * Blink(seconds);
        return c;
    }
};

// How much of the day's opacity the overlay has at `hours`: night before 05:55 and from 20:00, ramps between.
inline float NightAmount(float hours)
{
    const float t1 = std::clamp((hours - 5.9166665f) * 12.0f, 0.0f, 1.0f);
    const float t2 = std::clamp(hours - 19.0f, 0.0f, 1.0f);
    return std::max(1.0f - t1, t2);
}

inline float Smoothstep(float edge0, float edge1, float x)
{
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// The dashes of a dashed line from `from` to `to` metres along it: [start, end) pieces of `dash` every `period`,
// the pattern's first dash centred on `centre`.
template <typename F> void ForEachDash(float from, float to, float dash, float period, float centre, F &&each)
{
    const float first = centre - dash * 0.5f - std::ceil((centre - dash * 0.5f - from) / period) * period;
    for (float s = first; s < to; s += period)
    {
        const float a = std::max(s, from), b = std::min(s + dash, to);
        if (b > a)
            each(a, b);
    }
}

// The strokes of a distance label: seven-segment digits three units wide, five high, in cells of four, each stroke
// from (x0, y0) to (x1, y1) in units from the label's centre (y up).
template <typename F> void ForEachLabelStroke(int value, F &&each)
{
    static constexpr uint8_t kSegments[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
    // a b c d e f g: top, upper right, lower right, bottom, lower left, upper left, middle
    static constexpr float kStroke[7][4] = {{0, 5, 3, 5},    {3, 5, 3, 2.5f}, {3, 2.5f, 3, 0},   {0, 0, 3, 0},
                                            {0, 0, 0, 2.5f}, {0, 2.5f, 0, 5}, {0, 2.5f, 3, 2.5f}};
    const std::string digits = std::to_string(value);
    const float width = static_cast<float>(digits.size()) * 4.0f - 1.0f;
    for (size_t i = 0; i < digits.size(); i++)
    {
        const float x = static_cast<float>(i) * 4.0f - width * 0.5f;
        const uint8_t mask = kSegments[digits[i] - '0'];
        for (int k = 0; k < 7; k++)
            if (mask & (1u << k))
                each(x + kStroke[k][0], kStroke[k][1] - 2.5f, x + kStroke[k][2], kStroke[k][3] - 2.5f);
    }
}

// The arc before a locked ship on the water (x, z): `ends` of its chord, `centre` and `radius` of its circle, which
// bulges towards the own ship, and the bearings `from`..`to` of its points seen from the centre.
struct TargetArc
{
    glm::vec2 centre{}, toward{}; // `toward`: unit, from the target to the own ship
    float radius = 0.0f, half = 0.0f;
    float widest = 0.0f; // the radius of the arc bent by end_angle, the measure of ticks and far strokes
    int ticks = 0;
    float sharp = 0.0f; // 1 within 100 m (strokes of pixels), 0 past 150 m (strokes of metres)
    // A point of the arc, `t` from -1 to 1 along it.
    [[nodiscard]] glm::vec2 At(float t) const
    {
        const glm::vec2 right(toward.y, -toward.x);
        const float a = t * half;
        return centre + radius * (std::sin(a) * right + std::cos(a) * toward);
    }
};

// `beam` and `length`: the target's box; `heading`: its yaw. Empty when the ships stand on one point.
inline std::optional<TargetArc> TargetArcFor(const TargetMarkerSettings &m, const glm::vec2 &own,
                                             const glm::vec2 &target, float heading, float beam, float length)
{
    const glm::vec2 offset = target - own;
    const float distance = std::sqrt(offset.x * offset.x + offset.y * offset.y);
    if (!(distance > 1e-4f))
        return std::nullopt;
    const glm::vec2 u = offset / distance;
    const glm::vec2 forward(std::sin(heading), std::cos(heading)), right(forward.y, -forward.x);
    constexpr float kDegree = 0.017453292f;
    const float endOn = std::asin(std::clamp(std::abs(glm::dot(forward, u)), 0.0f, 1.0f)) / (0.5f * 3.14159265f);
    const float size =
        std::clamp(beam * m.ship_size_scale, m.minimum_size, m.maximum_size) * m.width_scale * m.end_width;
    TargetArc arc;
    arc.half = ((1.0f - endOn) * m.minimum_bend_angle + endOn * m.end_angle) * 0.5f * kDegree;
    arc.radius = std::max(size / std::sin(arc.half), 0.001f);
    arc.widest = std::max(size / std::sin(m.end_angle * 0.5f * kDegree), 0.001f);
    arc.ticks = static_cast<int>(std::clamp(std::round(m.tick_count), 0.0f, 64.0f));
    // the end gap closes as the ships come within 100 m, the arc then touching the hull
    const float depth = 0.5f * (std::abs(glm::dot(u, right)) * beam + std::abs(glm::dot(u, forward)) * length);
    const float t = std::clamp((distance - 100.0f) * 0.02f, 0.0f, 1.0f);
    const float far = t * t * (3.0f - 2.0f * t);
    const glm::vec2 chord = target - u * (depth + m.end_gap * far);
    arc.toward = -u;
    arc.centre = chord - arc.toward * (arc.radius * std::cos(arc.half));
    arc.sharp = 1.0f - far;
    return arc;
}

inline float LabelWidthUnits(int value)
{
    return static_cast<float>(std::to_string(value).size()) * 4.0f - 1.0f;
}
} // namespace storm::sea_ai
