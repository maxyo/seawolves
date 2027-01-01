// The ships' foam as patches laid on the water, for a game whose FFT settings describe it (scene_data
// FftShipFoamPatches): each hull lays patches from its two bow sides and its stern by the distance it travels, which
// drift, spread, stretch, fade and die on the water after it, as that game's engine simulates them on the CPU; the
// renderer draws them into the ship wake's foam (render::EffectsShipFoam).
#pragma once

#include "storm/render/ship_wake.hpp"
#include "storm/scene_data/scene_data.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace storm::sea
{

// A hull as the patches take it: its stable identity, the middle of its waterline (absolute world x, z), its unit
// heading, the waterline's length and largest beam (metres), its speed over the water along the heading (m/s), the
// waterline's half beam at eight stations ((k + 0.5) / 8 of its length from the stern) and whether it is the
// player's (always among the ships with patches).
struct ShipFoamHull
{
    uint64_t identity = 0;
    glm::dvec2 middle{};
    glm::vec2 forward{0.0f, 1.0f};
    float length = 1.0f, beam = 1.0f, speed = 0.0f;
    std::array<float, 8> half_beam{};
    bool player = false;
};

class ShipFoamPatches
{
  public:
    // The most patches one hull keeps (that engine's limit per ship).
    static constexpr size_t kMaxPerShip = 128;

    // Advances the patches by `dt` seconds with this frame's hulls and the camera (absolute world): the nearest
    // hulls within reach lay new ones, the others' patches are dropped.
    void Update(const scene_data::FftShipFoamPatches &settings, std::span<const ShipFoamHull> hulls, glm::dvec3 camera,
                float dt);
    // The live patches as drawn this frame, places in metres from `origin` (absolute world x, z), faded by their age
    // and by the camera's distance (`camera` as in Update).
    void Patches(const scene_data::FftShipFoamPatches &settings, glm::dvec2 origin, glm::dvec3 camera,
                 std::vector<render::EffectsShipFoamPatch> &out) const;
    // The ships whose patches are kept and their patches, for the checks.
    size_t Ships() const
    {
        return tracks_.size();
    }
    size_t Count() const;
    void Clear()
    {
        tracks_.clear();
    }

  private:
    struct Patch
    {
        glm::dvec2 origin{};                   // where it was laid
        glm::vec2 velocity{}, drift{}, axis{}; // its push (slowed by `drag`), its steady drift, its unit axis
        float age = 0.0f, lifetime = 0.0f;     // seconds
        float length = 0.0f, width = 0.0f;     // half extents when laid: along the axis, across it
        float density = 0.0f, growth = 0.0f;   // its strength, how fast it spreads (m/s)
        float drag = 0.0f, seed = 0.0f;
        bool stern = false; // laid by the stern (else by a bow side)
    };
    // A hull's patches and where its three sources (the port and starboard bow, the stern) laid their last ones.
    struct Track
    {
        uint64_t identity = 0;
        glm::dvec2 middle{};
        glm::vec2 forward{0.0f, 1.0f};
        std::array<glm::dvec2, 3> point{};
        std::array<float, 3> to_next{}; // metres still to travel before the source lays its next patch
        uint32_t laid = 0;
        float step = 0.0f; // seconds of its last frame
        std::vector<Patch> patches;
    };
    void Advance(const scene_data::FftShipFoamPatches &settings, const ShipFoamHull &hull, Track &track, bool fresh,
                 size_t budget, float dt);

    std::vector<Track> tracks_;
};

} // namespace storm::sea
