#include "prop_lights.hpp"

#include "string_compare.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

namespace storm::location
{
namespace
{
// The locator groups Caribbean Legend's engine lights a prop's locators by.
constexpr std::array<std::string_view, 20> kLightGroups{
    "light",          "candles",       "candles_medium", "chandeliers", "heaters",   "fireglows",    "torchlightes",
    "torchlightes_o", "fonar",         "lamp",           "handledlamp", "fonarwall", "ship_lantern", "blueteleport",
    "redteleport",    "greenteleport", "magsteleport",   "incas_light", "incas_sky", "outside"};

struct Flame
{
    std::string_view group, effect;
    float lift; // metres up from the locator, times the prop's scale
};
// Their flames per locator group; a heater burns as one fire indoors, as two camp fires where the place has them.
constexpr std::array<Flame, 3> kFlames{{{"candles_p", "locator_candles_p", 0.04f},
                                        {"torchlightes_p", "locator_torch_p", -0.07f},
                                        {"torchlightes_o_p", "locator_torch_o_p", -0.07f}}};

bool IsLightGroup(std::string_view group)
{
    return std::ranges::any_of(kLightGroups, [&](std::string_view g) { return storm::iEquals(g, group); });
}
} // namespace

PropLighting PropLightingOf(std::span<const ContainerLocator> locators, const glm::mat4 &transform,
                            const PropLightingRules &rules)
{
    PropLighting out;
    const auto type_of = [&](std::string_view group) {
        if (!rules.light_group.empty())
            return rules.light_group;
        return rules.group_type ? rules.group_type(std::string(group)) : std::string();
    };
    // The flames' lifts scale with the prop (their engine: the cube root of the placement's volume scale).
    const float det = std::abs(glm::determinant(glm::mat3(transform)));
    const float scale = std::isfinite(det) && det > 0.0f ? std::clamp(std::cbrt(det), 0.001f, 1000.0f) : 1.0f;
    for (const ContainerLocator &locator : locators)
    {
        const glm::vec3 at(transform * locator.transform[3]);
        if (IsLightGroup(locator.group))
        {
            std::string type = type_of(locator.group);
            if (type.empty())
                out.problems.push_back("light locator " + locator.group + "." + locator.name + " has no light type");
            else
                out.lights.push_back({std::move(type), at});
            continue;
        }
        if (locator.group.size() < 3 ||
            !storm::iEquals(std::string_view(locator.group).substr(locator.group.size() - 2), "_p"))
            continue;
        const std::string type = type_of(std::string_view(locator.group).substr(0, locator.group.size() - 2));
        if (storm::iEquals(locator.group, "heaters_p"))
        {
            if (rules.heaters_disabled)
                continue;
            if (rules.landfire)
                for (const float lift : {0.15f, 0.30f})
                    out.flames.push_back({"locator_heater_landfire", type, at + glm::vec3(0.0f, lift * scale, 0.0f)});
            else
                out.flames.push_back({"locator_heater_fire", type, at});
            continue;
        }
        const auto flame =
            std::ranges::find_if(kFlames, [&](const Flame &f) { return storm::iEquals(f.group, locator.group); });
        if (flame != kFlames.end())
            out.flames.push_back({std::string(flame->effect), type, at + glm::vec3(0.0f, flame->lift * scale, 0.0f)});
    }
    return out;
}

} // namespace storm::location
