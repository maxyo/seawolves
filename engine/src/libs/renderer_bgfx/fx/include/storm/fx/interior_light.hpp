// A game's interior light (Caribbean Legend: <folder>_interior_lighting.json and .irradiance beside an interior's
// models; scene_data's InteriorLighting and InteriorIrradiance): lighting volumes, oriented boxes in which the
// ambient is recoloured, and the light baked into a grid of probes per period of the day, added inside its volume
// (shaders/include/ff_interior.sh; renderer_bgfx/README.md, "Lamps").
#pragma once

#include <storm_glm.h>

#include <array>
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
    // A volume recolours the ambient inside it: its luminance times tint / luminance(tint) times tint_mix plus itself
    // times 1 - tint_mix, all times diffuse, faded in over blend_distance metres from the box's faces. Where volumes
    // overlap their recolourings are mixed by their fades, and the strongest fade applies the mix.
    struct Volume
    {
        InteriorBox box;
        float blend_distance = 0.5f, diffuse = 0.25f, tint_mix = 0.0f;
        glm::vec3 tint{1.0f, 0.84f, 0.68f};
        float exposure_ev = 0.75f; // added to the camera's exposure while the camera is inside, by its fade there
    };
    std::vector<Volume> volumes; // at most kInteriorVolumes
    // The baked light: probes laid over the grid's own box (where the bake put them, which need not be its volume's
    // box), added inside the volume `baked` (an index of volumes; -1: none) by that volume's fade.
    int baked = -1;
    InteriorBox grid;
    std::array<int, 3> dims{};                 // probes along the grid's axes
    std::array<std::vector<Probe>, 4> periods; // dawn, day, sunset, night; x fastest; empty: not baked
    float strength = 1.0f, saturation = 1.0f, directionality = 1.0f;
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

// The most windows that light a frame (the rows of u_fxInterior after the first six: one and four a window).
inline constexpr int kInteriorWindows = 8;

// A place's windows from its locators of the group good_rays (name, position): ray_<number>_<1..4> are the corners
// of window <number>, as Caribbean Legend marks them; `reversed`: the numbers of the windows whose corners run the
// other way round. `problems`: every locator that is not a corner and every window without its four corners (left
// out).
std::vector<InteriorLight::Window> InteriorWindows(std::span<const std::pair<std::string, glm::vec3>> locators,
                                                   std::span<const int> reversed, std::vector<std::string> &problems);

// The share of the hemisphere above a surface at `p` with the normal `n` that the window takes up, cosine-weighted
// (0..1), as that game lights by its windows: none behind the window or beyond its corners' distance from its middle
// plus `reach`, fading out over the last 35 % of that. ffInteriorWindow of ff_interior.sh mirrors it.
float WindowFormFactor(const InteriorLight::Window &window, float reach, glm::vec3 p, glm::vec3 n);

// u_fxInterior's rows from the seventh on for this frame: the light's colour (`sky` the sky's light on a wall looking
// out, taken at its brightest channel 1) times the windows' intensity at `daylight` (0 night .. 1 day), w how many
// windows follow; then per window its corners, the first one's w where its light ends. Of more than `most` windows
// those whose light begins nearest to `eye`. No windows, or no intensity: one row of zeros.
std::vector<std::array<float, 4>> PackInteriorWindows(const InteriorLight &light, glm::vec3 eye, float daylight,
                                                      glm::vec3 sky, int most);

// The world directions of a box's axes turned by Euler angles in degrees about x, y and z, as Caribbean Legend turns
// its volumes (y alone: x goes to (cos y, 0, -sin y)).
std::array<glm::vec3, 3> InteriorBoxAxes(glm::vec3 degrees);

// The box's coordinates of `p`, 0..1 over its size along each axis.
glm::vec3 InteriorBoxCoordinates(const InteriorBox &box, glm::vec3 p);
// 0 outside the box .. 1 at blend_distance inside its faces and further (smoothstep), as the game fades a volume in.
float InteriorCoverage(const InteriorLight::Volume &volume, glm::vec3 p);
// The EV the volumes add to the camera's exposure at `eye`: their exposure_ev mixed as their recolourings are.
float InteriorExposureEv(const InteriorLight &light, glm::vec3 eye);

// The room light's texture is kInteriorSlabs slabs of probes along z.
inline constexpr int kInteriorSlabs = 8;

// The probes of the hour, `shares` of each period (they sum to 1), as the room light's texture: a dims x by y by
// kInteriorSlabs * z image of RGBA floats. Slabs 0..3: the dc, then the first band along world x, y and z, the mean
// over the periods in which the probe is valid (saturation, directionality and strength applied); the first slab's
// alpha is the share of the hour in which it is valid. Slabs 4..7: the depths, one row of four bins a slab, of the
// period with the largest share (the periods are baked from the same geometry: 99.6 % of the depths of Caribbean
// Legend 2.0's 188 files agree between periods). Empty when no period of the shares is baked.
std::vector<float> BuildInteriorLight(const InteriorLight &light, const std::array<float, 4> &shares);

} // namespace storm::fx
