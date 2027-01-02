// CPU side of the sun shadows: still layers, a moving casters' layer and a far still layer where a place asks for it,
// all on one light basis and depth range. Design: renderer_bgfx/README.md, "Sun shadows".
#pragma once

#include "storm/fx/settings.hpp"
#include <storm_glm.h>

#include <array>
#include <span>

namespace storm::fx
{

// The shadowed region: a sphere of this radius around the focus (metres); shadows fade out over its last tenth.
// On land 30 m (finer texels than 40). At sea, where the focus is the
// player's ship and there is no static layer to keep fine, 45 m: a ship of the line with its bowsprit and the
// water beside it.
inline constexpr float kSunShadowRadius = 30.0f;
inline constexpr float kSunShadowRadiusSea = 45.0f;
// How far the region may move from the static layer's anchor before the layer is drawn again (each light axis).
inline constexpr float kSunStaticBand = 10.0f;
// How far towards the sun casters are still captured (masts, palms).
inline constexpr float kSunCasterReach = 120.0f;
// The still layers are drawn again when the sun is this far from the newest one's direction; receivers blend the two
// newest by the sun's way between them. 0.05 degrees: a 10 m caster's shadow under a 20-degree sun moves 7.5 cm, two
// Высокая texels, which the blend spreads over the step (1.4 s of a Caribbean Legend hour of 350 s).
inline constexpr float kSunStepDegrees = 0.05f;
// The light basis is turned to the shown direction when the projection's slant reaches this: a texel's footprint grows
// by 1/cos (0.4 % at 5 degrees), and the turn costs one redraw.
inline constexpr float kSunTurnDegrees = 5.0f;

// What a quality level spends on the sun shadows (the device classes' budget).
struct SunShadowBudget
{
    int size = 0; // texels per side of each layer (0: no sun shadows)
    // The still layers are read with the moving casters' tent (fx_sun_map.sh fxSunTent), which hides a coarse map's
    // texels; else with the wide filter of a fine map.
    bool still_tent = false;
};
SunShadowBudget SunShadowBudgetFor(ShadowQuality quality);

// Share of the sun's direct light a fully shadowed receiver loses, for a sun at height `sun_dir_y` (unit vector y).
// All of it: what stays in the shadow is the ambient (and the lamps), so a shadow reads as a shadow, about as dark
// as the baked ground shadows of the towns' lightmaps (shade / sun 0.4-0.6 in Town_Martinique day2). A low sun gives
// endless, shimmering shadows: they fade out between 7° and the horizon.
float SunShadowStrength(float sun_dir_y);

struct SunLayers
{
    // The light basis (unit, world): z points away from the sun, x and y span the maps. Each layer projects along its
    // own direction onto it (a slanted orthographic projection), so all share one view and one receiver coordinate.
    glm::vec3 right{1.0f, 0.0f, 0.0f}, up{0.0f, 0.0f, 1.0f}, forward{0.0f, -1.0f, 0.0f};
    glm::vec3 anchor{}; // light-space position of the layers' centre (x, y snapped to the static texels)
    std::array<float, 2> dynamic_center{};     // light-space x, y of the dynamic layer's centre (snapped to its texels)
    float static_half = 0.0f;                  // half the static layer's side, metres
    float dynamic_half = 0.0f;                 // ... the dynamic layer's
    float far_half = 0.0f;                     // ... the far layer's (0: there is none)
    float near_plane = 0.0f, far_plane = 0.0f; // light-space z range relative to the anchor (-r, r): the anchor at 0.5
    float static_texel = 0.0f, dynamic_texel = 0.0f; // world size of one texel
    int size = 0;
    // The still layers come in two slots while the sun moves over a place with still casters (Shadows' layers 0 and
    // 2 or 3, the far ones 2 and 4); else slot 0 alone.
    bool pair = false;
    std::array<glm::vec3, 2> still_sun{glm::vec3{0.0f, 1.0f, 0.0f}, glm::vec3{0.0f, 1.0f, 0.0f}}; // each slot's sun
    float blend = 0.0f; // receivers' weight of slot 1 (0: slot 0 alone)

    // World -> light space around the anchor (row-vector convention, as bx); `origin`: the world position the
    // caller's coordinates are relative to (a camera-relative device world).
    std::array<float, 16> View(glm::vec3 origin = {}) const;
    // Light space -> clip (depth 0..1 over [near, far]) unslanted (the receivers' coordinate), of a still slot, of the
    // far layer's slot, of the dynamic layer.
    std::array<float, 16> StaticProjection() const;
    std::array<float, 16> StillProjection(int slot) const;
    std::array<float, 16> FarProjection(int slot) const;
    std::array<float, 16> DynamicProjection() const;
    // The direction a layer projects along: towards the sun, slot's or the blend of both (the dynamic layer's).
    glm::vec2 Slant(glm::vec3 sun) const;
    glm::vec2 DynamicSlant() const;
    // The unslanted static uv (0..1, top-left origin) and depth (0..1) of a world position: the receivers' coordinate.
    glm::vec3 StaticCoord(glm::vec3 world) const;
    // A layer's uv is the receivers' plus (depth - 0.5) times this (top-left origin), of a slant.
    glm::vec2 UvSlant(glm::vec2 slant) const;
    // A still slot's uv and depth of a world position.
    glm::vec3 StillCoord(glm::vec3 world, int slot) const;
    // The dynamic layer's uv of its slanted static one: uv * [0] + ([1], [2]) (top-left origin for both).
    glm::vec3 DynamicFromStatic() const;
    // The far layer's: (uv - 0.5) * this + 0.5 (both centred on the anchor); 0 without one.
    float FarFromStatic() const;
    // Light-space x, y of a world point projected along the dynamic layer's direction onto the anchor's plane, and z.
    glm::vec3 DynamicLight(glm::vec3 world) const;
};

// What a place's still layers do as the sun moves.
enum class SunStill
{
    None,       // no still casters (the sea): nothing to draw; the layers follow the sun every frame
    Blend,      // drawn by kSunStepDegrees, receivers blend the two newest
    EveryFrame, // drawn every frame along the sun (Settings::sun_every_frame)
};

// Decides, frame by frame, where the layers are and which still slot is drawn.
class SunLayerTracker
{
  public:
    enum class Redraw
    {
        None,
        First, // nothing was drawn yet (a new place, quality, device, mode)
        Jump,  // the sun moved by more than a step since the last frame (a skip of time, a game's own step): no blend
        Band,  // the shadowed region left the guard band: drawn around it along the shown direction
        Turn,  // the slant reached kSunTurnDegrees: the basis turned to the shown direction
        Pair,  // the sun began to move: the second slot exists from now on, slot 0 drawn along the shown direction
        Sun,   // the sun moved by kSunStepDegrees: the older slot drawn along it
        Frame, // SunStill::EveryFrame
    };
    struct Frame
    {
        SunLayers layers;
        Redraw redraw = Redraw::None;
        int slot = -1; // the still slot to draw (-1: none)
    };
    // `sun`: towards the sun; `focus`: the shadowed region's centre, absolute world; `size`: texels per side;
    // `radius`: the region's (kSunShadowRadius, kSunShadowRadiusSea); `far_radius`: how far the still geometry's
    // shadows reach when a place asks for more than the region (the far layer); not more than `radius`: no far layer.
    Frame Advance(glm::vec3 sun, glm::vec3 focus, int size, float radius = kSunShadowRadius, float far_radius = 0.0f,
                  SunStill still = SunStill::Blend);
    // The layers' content is void (geometry, a cut-out texture, quality or the device changed).
    void Invalidate()
    {
        valid_ = false;
    }
    bool valid() const
    {
        return valid_;
    }

  private:
    // Basis along `basis_sun`, anchored at `focus`; slot 0 holds `slot_sun`, the other none.
    void Rebuild(glm::vec3 basis_sun, glm::vec3 slot_sun, glm::vec3 focus);
    // The direction the receivers see now: the blend of the two slots (the newest alone without the other).
    glm::vec3 Shown() const;
    bool valid_ = false;
    SunStill still_ = SunStill::None;
    SunLayers drawn_{};
    int newest_ = 0;       // the slot drawn last
    bool both_ = false;    // the other slot holds the step before it, in this basis
    glm::vec3 last_sun_{}; // the last frame's sun
};

// The sun's map of a whole place, for what the place keeps per texel instead of per frame: the town light's ratio maps
// (effects/town_light.hpp) read the hour's sun on their texels from it. An orthographic view along the sun over the
// box of `ground` (the lightmapped geometry), casters up to `reach` metres towards the sun.
struct SunPlace
{
    glm::vec3 right{1.0f, 0.0f, 0.0f}, up{0.0f, 0.0f, 1.0f},
        forward{0.0f, -1.0f, 0.0f}; // the light basis, as SunLayers
    glm::vec3 sun{0.0f, 1.0f, 0.0f};
    std::array<float, 2> center{}, half{};     // light-space x, y of the map's rectangle
    float near_plane = 0.0f, far_plane = 0.0f; // light-space z
    std::array<float, 2> texel{};              // world size of one texel along x and y
    int size = 0;

    std::array<float, 16> View(glm::vec3 origin = {}) const; // world -> light space around (center, near)
    std::array<float, 16> Projection() const;                // -> clip, depth 0..1
    glm::vec3 Coord(glm::vec3 world) const;                  // uv (top-left origin) and depth
    // A sphere meets the map's box (its casters).
    bool Reaches(glm::vec3 center_world, float radius) const;
};
SunPlace ComputeSunPlace(glm::vec3 sun, std::span<const glm::vec3> ground, float reach, int size);

} // namespace storm::fx
