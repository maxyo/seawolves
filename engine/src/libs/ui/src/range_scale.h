// Where an amount stands along a slider's track (the range behaviour moves the knob by it, a template places the
// knob, the fill and the zones by `along(…)`): one formula for both.
#pragma once

#include <algorithm>
#include <optional>

namespace storm::ui
{

// An amount within `low`…`high`, of which `floor`…`ceiling` can be reached. With an `origin` (what a deal starts from)
// the track has the origin in its middle and each half spans its own way to the reach's end: the left one the
// amounts from `floor` to the origin, the right one those from the origin to `ceiling`. A way with nothing to
// cover (the origin is its end) is a half the knob does not enter. Without an origin the track is linear over
// `low`…`high`.
struct RangeScale
{
    double low = 0.0, high = 100.0;
    double floor = 0.0, ceiling = 100.0;
    std::optional<double> origin;

    // The reach lies within low…high and holds the origin: a deal cannot be started from an amount it cannot take.
    static RangeScale Of(double low, double high, std::optional<double> floor, std::optional<double> ceiling,
                         std::optional<double> origin)
    {
        RangeScale scale;
        scale.low = std::min(low, high);
        scale.high = std::max(low, high);
        scale.floor = std::clamp(floor.value_or(scale.low), scale.low, scale.high);
        scale.ceiling = std::clamp(ceiling.value_or(scale.high), scale.floor, scale.high);
        if (origin && *origin >= scale.low && *origin <= scale.high)
        {
            scale.origin = *origin;
            scale.floor = std::min(scale.floor, *origin);
            scale.ceiling = std::max(scale.ceiling, *origin);
        }
        return scale;
    }

    // 0…1 along the track of `value`.
    double Along(double value) const
    {
        if (!origin)
            return high != low ? (std::clamp(value, low, high) - low) / (high - low) : 0.0;
        const double at = std::clamp(value, floor, ceiling);
        if (at <= *origin)
            return *origin > floor ? 0.5 * (at - floor) / (*origin - floor) : 0.5;
        return 0.5 + 0.5 * (at - *origin) / (ceiling - *origin);
    }

    // The amount at `t` (0…1) along the track, not rounded.
    double At(double t) const
    {
        if (!origin)
            return low + t * (high - low);
        if (t <= 0.5)
            return *origin - (0.5 - t) * 2.0 * (*origin - floor);
        return *origin + (t - 0.5) * 2.0 * (ceiling - *origin);
    }

    // What `step` rounds from: the amounts of a track stand a whole number of steps from it.
    double Anchor() const
    {
        return origin ? *origin : low;
    }
};

} // namespace storm::ui
