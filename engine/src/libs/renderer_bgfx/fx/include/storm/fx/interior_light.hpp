// A game's interior light (Caribbean Legend: <folder>_interior_lighting.json and .irradiance beside an interior's
// models; scene_data's InteriorLighting and InteriorIrradiance): lighting volumes, oriented boxes in which the
// ambient is recoloured, and the light baked into a grid of probes per period of the day, added inside its volume
// (shaders/include/ff_interior.sh; renderer_bgfx/README.md, "Lamps").
#pragma once

#include <storm_glm.h>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace storm::fx
{

// An oriented box: centre, size and the world directions of its axes (InteriorBoxAxes).
struct InteriorBox
{
    glm::vec3 center{0.0f}, size{1.0f};
    std::array<glm::vec3, 3> axes{glm::vec3{1, 0, 0}, glm::vec3{0, 1, 0}, glm::vec3{0, 0, 1}};
};

// The most lighting volumes a place draws: Caribbean Legend 2.0's 194 interior light files have one each, but for the
// passage behind a shore with four.
inline constexpr int kInteriorVolumes = 4;

struct InteriorLight
{
    struct Probe
    {
        glm::vec3 dc{0.0f};
        std::array<glm::vec3, 3> l1{}; // e(n) = dc + n.x l1[0] + n.y l1[1] + n.z l1[2], world axes
        bool valid = false;
        // Metres to the nearest surface in 16 octahedral bins of the direction from the probe (bin x + 4 y).
        std::array<float, 16> depth{};
    };
    // What a volume is set to in one period of the day.
    struct Settings
    {
        float diffuse = 0.25f, tint_mix = 0.0f;
        glm::vec3 tint{1.0f, 0.84f, 0.68f};
        float exposure_ev = 0.75f; // added to the camera's exposure while the camera is inside, by its fade there
        float strength = 1.0f, saturation = 1.0f, directionality = 1.0f; // of the baked light
        glm::vec3 window_tint{1.0f}; // the colour the windows' light takes in the volume, by its hue alone
    };
    // The light baked for a volume: probes laid over the grid's own box (where the bake put them, which need not be
    // the volume's box), added inside the volume by its fade.
    struct Grid
    {
        InteriorBox box;
        std::array<int, 3> dims{};                 // probes along the box's axes; all 0: nothing is baked
        std::array<std::vector<Probe>, 4> periods; // dawn, day, sunset, night; x fastest; empty: not baked
        // How much of each of the place's windows each probe sees, 0..255: `windows` bytes a probe, in the order of
        // InteriorLight::windows; 0: not baked, the windows light the volume unhindered.
        int windows = 0;
        std::vector<uint8_t> sight;
        size_t count() const
        {
            return size_t(dims[0]) * size_t(dims[1]) * size_t(dims[2]);
        }
    };
    // A volume recolours the ambient inside it: its luminance times tint / luminance(tint) times tint_mix plus itself
    // times 1 - tint_mix, all times diffuse, faded in over blend_distance metres from the box's faces. Where volumes
    // overlap their recolourings are mixed by their fades, and the strongest fade applies the mix.
    struct Volume
    {
        InteriorBox box;
        float blend_distance = 0.5f;
        std::array<Settings, 4> periods; // dawn, day, sunset, night
        bool static_lighting = false;    // the day's settings and light at every hour
        Grid grid;
    };
    std::vector<Volume> volumes; // at most kInteriorVolumes
    // The windows the daylight comes in through (InteriorWindows) and their light by day and by night: `intensity`
    // times the share of the hemisphere the window takes up at a surface, out to `reach` metres from the window.
    struct Window
    {
        std::array<glm::vec3, 4> corners; // in order around it; it lights the side cross(1 - 0, 2 - 0) points to
    };
    struct WindowLevel
    {
        float intensity = 0.0f, reach = 0.0f;
    };
    std::vector<Window> windows;
    WindowLevel window_day, window_night;
};

// The most windows that light a frame.
inline constexpr int kInteriorWindows = 8;

// A place's windows from its locators of the group good_rays (name, position): ray_<number>_<1..4> are the corners
// of window <number>, as Caribbean Legend marks them; `reversed`: the numbers of the windows whose corners run the
// other way round.
struct InteriorWindowSet
{
    std::vector<InteriorLight::Window> windows;
    // Why a window is none: it has a corner twice or not at all or is not a flat convex quad.
    std::vector<std::string> left_out;
    std::vector<std::string> strays; // the locators that are no window's corner
};
InteriorWindowSet InteriorWindows(std::span<const std::pair<std::string, glm::vec3>> locators,
                                  std::span<const int> reversed);
// Whether the game's own bake lit the place by just as many windows (`baked`: the windows each of its grids counts, 0
// for one without): what is left out here was then no window to the game either, and its data is as it means it.
bool WindowsAsBaked(size_t windows, std::span<const int> baked);

// The share of the hemisphere above a surface at `p` with the normal `n` that the window takes up, cosine-weighted
// (0..1), as that game lights by its windows: none behind the window or beyond its corners' distance from its middle
// plus `reach`, fading out over the last 35 % of that. ffInteriorWindow of ff_interior.sh mirrors it.
float WindowFormFactor(const InteriorLight::Window &window, float reach, glm::vec3 p, glm::vec3 n);

// The windows' rows of u_fxInterior for this frame: the light's colour (`sky` the sky's light on a wall looking out,
// taken at its brightest channel 1), w the windows' intensity at `daylight` (0 night .. 1 day); then per window its
// corners, the first one's w where its light ends, the second one's the window's index in the place's list. Of more
// than `most` windows those whose light begins nearest to `eye`. No windows, or no intensity: one row of zeros.
std::vector<std::array<float, 4>> PackInteriorWindows(const InteriorLight &light, glm::vec3 eye, float daylight,
                                                      glm::vec3 sky, int most);

// How far a beam goes into the room, metres (Caribbean Legend's rooms: 4.47).
inline constexpr float kWindowRayLength = 4.5f;

// A beam: the window's parallelogram drawn out along the light.
struct WindowRay
{
    // From a point to its place in the beam: x, y across the window and z along the beam, each 0..1 inside.
    std::array<glm::vec4, 3> rows;
    std::array<glm::vec3, 8> corners;
    float light = 0.0f; // 0..1
};
// The beam of `window`; `to_light` the unit way to the sun, `sun` the share of its light (0: a grey sky's or none),
// `daylight` 0 night .. 1 day. Where the sun stands before the window the beam follows its rays, elsewhere it is the
// sky's: weaker, and falling gently into the room. None by night.
std::optional<WindowRay> MakeWindowRay(const InteriorLight::Window &window, const glm::vec3 &to_light, float sun,
                                       float daylight);
// The beam's light at `p`, 0..1, without the air's (fs_fx_window_ray.sc mirrors it).
float WindowRayAt(const WindowRay &ray, const glm::vec3 &p);

// The world directions of a box's axes turned by Euler angles in degrees about x, y and z, as Caribbean Legend turns
// its volumes (y alone: x goes to (cos y, 0, -sin y)).
std::array<glm::vec3, 3> InteriorBoxAxes(glm::vec3 degrees);

// The box's coordinates of `p`, 0..1 over its size along each axis.
glm::vec3 InteriorBoxCoordinates(const InteriorBox &box, glm::vec3 p);
// 0 outside the box .. 1 at blend_distance inside its faces and further (smoothstep), as the game fades a volume in.
float InteriorCoverage(const InteriorLight::Volume &volume, glm::vec3 p);
// The EV the volumes add to the camera's exposure at `eye`: their exposure_ev mixed as their recolourings are.
float InteriorExposureEv(const InteriorLight &light, const std::array<float, 4> &shares, glm::vec3 eye);

// The volume's settings of the hour: `shares` of each period (they sum to 1) mixed, the day's under static lighting.
InteriorLight::Settings InteriorSettings(const InteriorLight::Volume &volume, const std::array<float, 4> &shares);

// One period's bake as the game's file holds it: a grid of its own density over the box all the periods share.
struct InteriorBake
{
    std::array<int, 3> dims{};
    std::vector<InteriorLight::Probe> probes; // empty: the period is not baked
};
// The periods' bakes and the windows' sight (`windows` bytes a probe of the period `sight_period`) as one grid. A room
// may be baked in denser probes for one period than for the others: all take the lattice of the densest, so the light
// of the hour is a mix probe by probe. A probe between the bake's own takes the mean of the valid ones around it, those
// that see it before those behind a wall; whether it is valid and its depths are the densest bake's.
InteriorLight::Grid InteriorGrid(const InteriorBox &box, std::array<InteriorBake, 4> bakes, int windows,
                                 std::vector<uint8_t> sight, int sight_period);

// The room light's texture is a stack of slabs of probes along z for every grid: eight, then one for every four
// windows of its sight.
inline constexpr int kInteriorSlabs = 8;
int InteriorSlabs(const InteriorLight::Grid &grid);

// A volume's probes of the hour, `shares` of each period (they sum to 1), as its part of the room light's texture: a
// dims x by y by InteriorSlabs * z image of RGBA floats. Slabs 0..3: the dc, then the first band along world x, y and
// z, the mean over the periods in which the probe is valid (saturation, directionality and strength applied); the
// first slab's alpha is the share of the hour in which it is valid. Slabs 4..7: the depths, one row of four bins a
// slab, of the period with the largest share (the periods are baked from the same geometry: 99.6 % of the depths of
// Caribbean Legend 2.0's 188 files agree between periods). Slabs from 8: how much of each window is hidden from the
// probe, 0..1 times the first slab's alpha, so that filtered it divides by the filtered alpha. Empty when no period of
// the shares is baked.
std::vector<float> BuildInteriorLight(const InteriorLight::Volume &volume, const std::array<float, 4> &shares);

// Every volume's part (BuildInteriorLight) in one texture, one above the other along z.
struct InteriorTexels
{
    std::array<int, 3> size{}; // of the texture; all 0: no volume's probes light this hour
    std::vector<int> first;    // per volume: the texture's z its part begins at (-1: none)
    std::vector<float> rgba;
};
InteriorTexels BuildInteriorTexels(const InteriorLight &light, const std::array<float, 4> &shares);

} // namespace storm::fx
