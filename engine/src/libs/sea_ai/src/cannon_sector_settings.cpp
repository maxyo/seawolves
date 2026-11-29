#include "cannons_range.hpp"

#include <fmt/format.h>
#include <nlohmann/json.hpp>

namespace storm::sea_ai
{
namespace
{
struct Range
{
    const char *name;
    float CannonSectorSettings::*field;
    float min, max;
};

// The accepted ranges of that engine's settings table.
constexpr Range kRanges[] = {
    {"opacity", &CannonSectorSettings::opacity, 0.0f, 1.0f},
    {"inner_fade_distance", &CannonSectorSettings::inner_fade_distance, 0.0f, 1000.0f},
    {"number_padding", &CannonSectorSettings::number_padding, 0.0f, 100.0f},
    {"arc_fade_before_limit", &CannonSectorSettings::arc_fade_before_limit, 5.0f, 1000.0f},
    {"horizon_opacity_factor", &CannonSectorSettings::horizon_opacity_factor, 0.0f, 1.0f},
    {"line_width", &CannonSectorSettings::line_width, 0.0f, 20.0f},
    {"line_softness", &CannonSectorSettings::line_softness, 0.5f, 20.0f},
    {"horizon_width_factor", &CannonSectorSettings::horizon_width_factor, 0.1f, 1.0f},
    {"dash_length", &CannonSectorSettings::dash_length, 0.1f, 100.0f},
    {"dash_gap", &CannonSectorSettings::dash_gap, 0.1f, 100.0f},
    {"arc_spacing", &CannonSectorSettings::arc_spacing, 10.0f, 2000.0f},
    {"number_scale", &CannonSectorSettings::number_scale, 0.1f, 20.0f},
    {"sector_full_angle", &CannonSectorSettings::sector_full_angle, 0.0f, 89.9f},
    {"sector_hidden_angle", &CannonSectorSettings::sector_hidden_angle, 0.1f, 90.0f},
    {"transverse_opacity", &CannonSectorSettings::transverse_opacity, 0.0f, 1.0f},
    {"day_opacity_multiplier", &CannonSectorSettings::day_opacity_multiplier, 0.0f, 4.0f},
    {"night_opacity_multiplier", &CannonSectorSettings::night_opacity_multiplier, 0.0f, 4.0f},
};

// A colour is three or four numbers 0..1; the alpha defaults to one.
bool ReadColor(const nlohmann::json &json, const char *name, std::array<float, 4> &color, std::string &error)
{
    if (!json.contains(name))
        return true;
    const auto &value = json[name];
    if (!value.is_array() || value.size() < 3 || value.size() > 4)
    {
        error = fmt::format("{} must be three or four numbers", name);
        return false;
    }
    for (size_t i = 0; i < 4; i++)
    {
        color[i] = i < value.size() ? value[i].get<float>() : 1.0f;
        if (!std::isfinite(color[i]) || color[i] < 0.0f || color[i] > 1.0f)
        {
            error = fmt::format("{}[{}] = {} is outside 0..1", name, i, color[i]);
            return false;
        }
    }
    return true;
}
} // namespace

std::optional<CannonSectorSettings> ParseCannonSectorSettings(std::string_view text, std::string &error)
{
    const auto json = nlohmann::json::parse(text, nullptr, false);
    if (!json.is_object())
    {
        error = "the settings must be an object";
        return std::nullopt;
    }
    CannonSectorSettings settings;
    try
    {
        for (const Range &range : kRanges)
        {
            const float value = json.value(range.name, settings.*range.field);
            if (!std::isfinite(value) || value < range.min || value > range.max)
            {
                error = fmt::format("{} = {} is outside {}..{}", range.name, value, range.min, range.max);
                return std::nullopt;
            }
            settings.*range.field = value;
        }
        if (!ReadColor(json, "ready_color", settings.ready_color, error) ||
            !ReadColor(json, "reloading_color", settings.reloading_color, error))
            return std::nullopt;
    }
    catch (const nlohmann::json::exception &e)
    {
        error = e.what();
        return std::nullopt;
    }
    return settings;
}
} // namespace storm::sea_ai
