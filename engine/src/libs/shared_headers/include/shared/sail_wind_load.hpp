// What the sails of one ship take from the wind (MSG_SAIL_WIND_LOAD): the ship fills the inputs, the sails add up
// their area and the moment about the hull's forward axis.
#pragma once

#include "storm_glm.h"

struct SailWindLoad
{
    glm::dvec3 apparent_wind{0.0}; // m/s, the wind as the moving hull meets it
    glm::dvec3 centre{0.0};        // the point the moment is taken about
    glm::dvec3 forward{0.0};       // the hull's forward axis, unit
    double pressure = 0.0;         // the settings' sail pressure
    double air_density = 1.225;    // kg/m^3
    double area = 0.0;             // m^2 of cloth the wind works on
    double moment = 0.0;           // N m about `forward`
    double side_force = 0.0;       // N across the hull
    double lever_area = 0.0;       // the sum of area times the height above `centre`
};
