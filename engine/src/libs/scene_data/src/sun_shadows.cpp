// Resource/INI/shadows.json: the sun's penumbra.
#include "json_reader.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace storm::scene_data
{
using detail::Json;
using detail::Reader;

float SunShadows::WidestPenumbra() const
{
    const float half_angle = angular_diameter * 0.5f * std::numbers::pi_v<float> / 180.0f;
    return std::min(std::tan(half_angle) * blocker_distance, penumbra_limit);
}

SunShadows ParseSunShadows(std::string_view json, Report &report)
{
    Reader reader(report);
    SunShadows out;
    Json root;
    if (!reader.Parse(json, root))
        return out;
    reader.Object(root, "$", [&](const std::string &key, const Json &value, const std::string &path) {
        struct Range
        {
            const char *key;
            float SunShadows::*field;
            float lo, hi;
            const char *says;
        };
        static constexpr Range kRanges[] = {
            {"angular_diameter", &SunShadows::angular_diameter, 0.0f, 5.0f, "must be in 0..5"},
            {"blocker_distance", &SunShadows::blocker_distance, 1.0f, 200.0f, "must be in 1..200"},
            {"penumbra_limit", &SunShadows::penumbra_limit, 0.01f, 2.0f, "must be in 0.01..2"}};
        const auto range = std::ranges::find(kRanges, key, &Range::key);
        if (range == std::end(kRanges))
            return false;
        float &field = out.*(range->field);
        const float before = field;
        if (reader.Float(value, path, field) && !(field >= range->lo && field <= range->hi))
        {
            reader.Error(path, range->says);
            field = before;
        }
        return true;
    });
    return out;
}

} // namespace storm::scene_data
