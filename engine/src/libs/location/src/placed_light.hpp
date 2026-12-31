// The lights the scripts of a place keep by name on it ("effectLights": of a spell, a gate, a burning house).
#pragma once

#include "attributes.h"
#include "string_compare.hpp"

#include <storm_glm.h>

#include <algorithm>
#include <string>
#include <vector>

namespace storm::location
{
struct PlacedLight
{
    std::string key;  // its name among its owner's lights: the same one is moved, not lit anew
    std::string type; // the lights.ini section
    glm::vec3 position{};
    float scale = 1.0f; // times every length of the type: its range, core and falloff, its glow; not its brightness
};

// The object's children, each with a "profile" (the type), x, y, z and a "scale" (1 without); what lights nothing (no
// profile, a scale of 0) is left out.
inline std::vector<PlacedLight> ReadPlacedLights(const ATTRIBUTES &list)
{
    std::vector<PlacedLight> lights;
    for (size_t i = 0; i < list.GetAttributesNum(); ++i)
    {
        const ATTRIBUTES &of = *list.GetAttributeClass(i);
        const char *type = of.GetAttribute("profile");
        const float scale = of.GetAttributeAsFloat("scale", 1.0f);
        if (type && *type && scale > 0.0f)
            lights.push_back({.key = list.GetAttributeName(i),
                              .type = type,
                              .position = {of.GetAttributeAsFloat("x"), of.GetAttributeAsFloat("y"),
                                           of.GetAttributeAsFloat("z")},
                              .scale = scale});
    }
    return lights;
}

// Which of an owner's lights go: those whose key it no longer has, or has with another type.
inline bool StillPlaced(const std::vector<PlacedLight> &lights, const std::string &key, const std::string &type)
{
    return std::ranges::any_of(lights, [&](const PlacedLight &l) { return l.key == key && storm::iEquals(l.type, type); });
}
} // namespace storm::location
