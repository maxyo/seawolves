// The lights and flames a placed prop carries (Caribbean Legend): its model's locators in the light groups light the
// place with the prefab's light type, its flame locators ("<group>_p") play the flame. The engine adds them, not the
// scripts: the game's LocationSetLights and CreateParticles leave the locators a prop owns alone.
#pragma once

#include "object_library.hpp"

#include <functional>
#include <span>
#include <string>
#include <vector>

namespace storm::location
{

struct PropLight
{
    std::string type; // lights.ini section
    glm::vec3 position;
};

struct PropFlame
{
    std::string effect; // effects.json id
    std::string type;   // the light type whose hours show it
    glm::vec3 position;
};

struct PropLighting
{
    std::vector<PropLight> lights;
    std::vector<PropFlame> flames;
    std::vector<std::string> problems; // one line per locator left out
};

struct PropLightingRules
{
    std::string light_group;                                    // the prefab's; empty: none named
    std::function<std::string(const std::string &)> group_type; // a locator group's type in the place; empty: none
    bool landfire = false;         // the place has a "landfire" group: a heater burns as a camp fire
    bool heaters_disabled = false; // the place's heaters_disable
};

// `locators` in the prop's own space, `transform` the prop's placement.
PropLighting PropLightingOf(std::span<const ContainerLocator> locators, const glm::mat4 &transform,
                            const PropLightingRules &rules);

} // namespace storm::location
