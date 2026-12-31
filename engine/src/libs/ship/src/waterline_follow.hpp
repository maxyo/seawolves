// The waterline a ship reports for its wake, between two solutions of it (hull_waterline.h).
#pragma once

#include "storm/render/effects.hpp"

#include <cmath>

namespace storm::ship
{

inline constexpr float kWaterlineSettle = 0.3f; // seconds the reported waterline takes to follow the solved one

// Moves the waterline of `reported` towards that of `solved`, `seconds` of game time later. The waterline is solved
// ten times a second and its ends sit on the sections of the scan along the hull: taken as solved, everything that
// hangs on them (the wake's arms, the foam at the bow and the stern) jumps by most of a metre in one frame.
inline void FollowWaterline(render::EffectsWaveSource &reported, const render::EffectsWaveSource &solved, float seconds)
{
    const float k = 1.0f - std::exp(-seconds / kWaterlineSettle);
    const auto follow = [k](float &value, float to) { value += k * (to - value); };
    follow(reported.stern, solved.stern);
    follow(reported.stem, solved.stem);
    follow(reported.half_length, solved.half_length);
    follow(reported.half_width, solved.half_width);
    for (int i = 0; i < render::EffectsWaveSource::kHullStations; ++i)
    {
        follow(reported.station_side[i], solved.station_side[i]);
        follow(reported.station_half[i], solved.station_half[i]);
    }
}

} // namespace storm::ship
