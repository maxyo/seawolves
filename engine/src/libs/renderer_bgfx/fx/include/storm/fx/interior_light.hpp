// A game's interior light (Caribbean Legend: <folder>_interior_lighting.json and .irradiance beside an interior's
// models; scene_data's InteriorLighting and InteriorIrradiance): one lighting volume, an oriented box in which the
// ambient is recoloured and the light baked into a grid of probes per period of the day is added
// (shaders/include/ff_interior.sh; renderer_bgfx/README.md, "Lamps").
#pragma once

#include <storm_glm.h>

#include <array>
#include <vector>

namespace storm::fx
{

struct InteriorLight
{
    struct Probe
    {
        glm::vec3 dc{0.0f};
        std::array<glm::vec3, 3> l1{}; // e(n) = dc + n.x l1[0] + n.y l1[1] + n.z l1[2], world axes
        bool valid = false;
    };
    // The box: centre, size and world directions of its axes (InteriorBoxAxes).
    glm::vec3 center{0.0f}, size{1.0f};
    std::array<glm::vec3, 3> axes{glm::vec3{1, 0, 0}, glm::vec3{0, 1, 0}, glm::vec3{0, 0, 1}};
    std::array<int, 3> dims{};                 // probes along the axes
    std::array<std::vector<Probe>, 4> periods; // dawn, day, sunset, night; x fastest; empty: not baked
    float strength = 1.0f, saturation = 1.0f, directionality = 1.0f;
    // The ambient inside: its luminance times tint / luminance(tint) times tint_mix plus itself times 1 - tint_mix,
    // all times diffuse, faded in over blend_distance metres from the box's faces.
    float blend_distance = 0.5f, diffuse = 0.25f, tint_mix = 0.0f;
    glm::vec3 tint{1.0f, 0.84f, 0.68f};
    float exposure_ev = 0.75f; // added to the camera's exposure while the camera is inside, by its fade there
};

// The world directions of a box's axes turned by Euler angles in degrees about x, y and z, as Caribbean Legend turns
// its volumes (y alone: x goes to (cos y, 0, -sin y)).
std::array<glm::vec3, 3> InteriorBoxAxes(glm::vec3 degrees);

// The box's coordinates of `p`, 0..1 over its size along each axis.
glm::vec3 InteriorBoxCoordinates(const InteriorLight &light, glm::vec3 p);
// 0 outside the box .. 1 at blend_distance inside its faces and further (smoothstep), as the game fades a volume in.
float InteriorCoverage(const InteriorLight &light, glm::vec3 p);

// The probes of the hour, `shares` of each period (they sum to 1), as the room light's texture: a dims x by y by
// 4 * z image of RGBA floats, four slabs along z (the dc, then the first band along world x, y and z), each times the
// probe's validity, which the first slab's alpha holds; saturation, directionality and strength applied, so that a
// filtered sum over the alpha is the game's mean over the valid probes. Empty when no period of the shares is baked.
std::vector<float> BuildInteriorLight(const InteriorLight &light, const std::array<float, 4> &shares);

} // namespace storm::fx
