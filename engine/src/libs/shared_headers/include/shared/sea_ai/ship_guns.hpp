// The guns of one ship as its crew sees them (MSG_PEOPLES_ON_SHIP_GUNS): sea_ai fills the list, the sailors on deck
// follow it.
#pragma once

#include "storm_glm.h"

#include <vector>

struct ShipGun
{
    enum class Side
    {
        Left,
        Right,
        Front,
        Back
    };
    enum class State
    {
        Broken,
        Ready,  // nothing to do at it: loaded, or no ball to load
        Firing, // ordered to fire, `seconds` before the shot
        Loading // `seconds` before it is loaded
    };

    Side side = Side::Left;
    glm::vec3 position{0.0f}; // relative to the ship
    State state = State::Ready;
    float seconds = 0.0f;
};

using ShipGuns = std::vector<ShipGun>;
