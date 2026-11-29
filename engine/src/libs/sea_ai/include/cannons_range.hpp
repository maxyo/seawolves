#pragma once

// AI_MESSAGE_CANNONS_RANGE: the outlines of the player's fire zones on the sea, as the newer game's engine draws them
// with resource/INI/cannon_sector_settings.json: the board the camera looks along shows dashed sides, a solid range
// limit and dashed range arcs with their distances; a reloading board blinks in the reloading tint. The message's
// first three colours only switch it on; of the fourth only the alpha counts (the blink's height).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace storm::sea_ai
{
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

inline float LabelWidthUnits(int value)
{
    return static_cast<float>(std::to_string(value).size()) * 4.0f - 1.0f;
}
} // namespace storm::sea_ai
