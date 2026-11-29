#pragma once

#include <glm/vec2.hpp>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// The rangefinder of the newer games' aiming camera: a chart over the cannon dial at the bottom of the sea HUD, the
// aimed board's fire wedge seen from above with distances compressed (each 200 m band 0.8 of the one before), range
// arcs, the other ships, the forts, the aim and the own ship. Built here as screen-space coloured triangles and
// labels from plain numbers; AICannonAim gathers the numbers and draws the result.
namespace storm::sea_ai::rangefinder
{
// The chart's distance in metres of a real distance: 200 m bands, each 0.8 of the one before (1000 m at infinity).
float Compress(float metres);
// A range rounded up to the 200 m the arcs step by.
float RoundUpRange(float metres);

struct Layout
{
    float s = 1.0f;                           // the HUD scale everything is sized by
    float x0 = 0.0f;                          // the chart's centre line
    float clipY = 0.0f;                       // nothing is drawn below this line
    float originY = 0.0f;                     // the board's base, 6 s under the line
    float dialHalfW = 0.0f, dialHalfH = 0.0f; // the dial under the chart: the ellipse the chart's shadow ends at
    float pixelsPerMetre = 0.0f;
};

struct Rect
{
    float left, top, right, bottom;
};

// `hudScale` = Render.screen_y / iHudScale. The chart stands on the cannon dial (imageslist.CannonsReloadBack), or on
// the charge panel's centre (ammo.CannonsChargePos / CannonsChargePictureSize) when the scripts describe no dial.
Layout MakeLayout(float width, float height, float hudScale, const std::optional<Rect> &dial,
                  const std::optional<glm::vec2> &chargePos, const std::optional<glm::vec2> &chargeSize);

struct Ship
{
    glm::vec2 pos;   // world x, z
    float ay = 0.0f; // heading
    uint32_t color = 0;
};

struct Fort
{
    std::vector<glm::vec2> cannons; // world x, z of every cannon
    uint32_t color = 0;
    int32_t lockedCannon = -1; // the cannon the aim holds, -1 when none
};

struct Input
{
    Layout layout;
    float screenW = 0.0f, screenH = 0.0f;
    // the aimed board
    float halfZone = 0.0f;   // half its fire zone, radians
    float halfWidth = 0.0f;  // half its base across its axis, metres
    glm::vec2 centre{};      // its base centre, world x, z
    glm::vec2 axis{};        // its fire direction, world x, z, unit
    float rangeMax = 0.0f;   // the farthest its balls fly
    float rangeMin = 0.0f;   // the distance at its lowest elevation
    float rangeChart = 0.0f; // the range the chart reaches before rounding up
    glm::vec2 aim{};         // the aim point, world x, z
    float ownAy = 0.0f;
    std::vector<Ship> ships; // every other ship
    std::vector<Fort> forts;
    int fontHeight = 0;
    std::function<float(const std::string &text, float scale)> textWidth;
};

struct Vertex
{
    float x, y;
    uint32_t color;
};

struct Label
{
    std::string text;
    float x, y;
    uint32_t color;
};

struct Output
{
    std::vector<Vertex> triangles;
    std::vector<Label> labels;
    float textScale = 0.0f;
    bool full = false; // the vertex budget ran out
};

// Empty when the board or the screen gives nothing to chart.
Output Build(const Input &in);

// Groups of cannons standing within 150 m of each other (their engine's fort clusters), as cannon indices.
std::vector<std::vector<uint32_t>> FortClusters(const std::vector<glm::vec2> &cannons);
} // namespace storm::sea_ai::rangefinder
