// The waves and foam a ship's hull makes, for a game whose FFT settings describe them (scene_data FftShipWake): each
// hull becomes one emitter of the bow's V, the stern's arms and the keel's wash at its speed, as that game's engine
// builds them on the CPU; the renderer evaluates them per texel (render::EffectsShipWake).
#pragma once

#include "storm/render/ship_wake.hpp"
#include "storm/scene_data/scene_data.hpp"

#include <array>
#include <span>
#include <vector>

namespace storm::sea
{

// A hull as the wake takes it: the middle of its waterline (absolute world x, z), its unit heading, the waterline's
// length and largest beam (metres), its speed over the water along the heading (m/s) and the waterline's half beam
// at eight stations, at (k + 0.5) / 8 of its length from the stern.
struct ShipWakeHull
{
    glm::dvec2 middle{};
    glm::vec2 forward{0.0f, 1.0f};
    float length = 1.0f, beam = 1.0f, speed = 0.0f;
    std::array<float, 8> half_beam{};
};

// The hull's emitter, its places in metres from `origin` (absolute world x, z).
render::EffectsShipWakeEmitter BuildShipWakeEmitter(const scene_data::FftShipWake &wake, const ShipWakeHull &hull,
                                                    glm::dvec2 origin);

// The square the wake is drawn into: centred on `around`'s bounds (the player's hull; none: `fallback`), at least the
// settings' smallest size and 1.25 times the emitter's diagonal, as that engine sizes it.
struct ShipWakeSquare
{
    glm::dvec2 centre{};
    float size = 0.0f;
};
ShipWakeSquare ShipWakeSquareOf(const scene_data::FftShipWake &wake, const ShipWakeHull *around, glm::dvec2 fallback);

// The emitters of `hulls` whose bounds meet `square` (a hull too slow for any arm only with contact foam), nearest to
// its centre first, at most `limit`; places from the square's centre. Returns how many met it (more than `limit`: the
// farthest are left out).
size_t ShipWakeEmitters(const scene_data::FftShipWake &wake, std::span<const ShipWakeHull> hulls,
                        const ShipWakeSquare &square, size_t limit, std::vector<render::EffectsShipWakeEmitter> &out);

} // namespace storm::sea
