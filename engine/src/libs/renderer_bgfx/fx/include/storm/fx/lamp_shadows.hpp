// CPU side of the lamps that relight a location per pixel, each with its own shadow maps (the renderer's part:
// src/effects/lamp_shadows.hpp). Candles of one fixture merge into one lamp; a lamp lights within its radius; the
// lamps around the camera get a slot: six cube faces in a 2D depth atlas holding the distance to the lamp, and a
// number in the lamp grid that tells every cell of the place which lamps reach it. The room light is the colour the
// place's own baked vertex colours have around a point: the ambient of the models that walk through it.
//
// Face convention (shared with ff_lamps.sh ffLampVisibility): for L = P - lamp, the face is the axis with the
// largest |component|; u = dot(L, right) / |major|, v = dot(L, up) / |major|, both -1..1 over the face (a guard band
// widens the projected field so filtering never reads the neighbour face). The faces hold the hardware depth of their
// own perspective projection (LampFaceDepth): no caster writes its depth itself, so early depth testing stays on.
#pragma once

#include "storm/fx/light_falloff.hpp"
#include "storm/fx/aggregate_light.hpp"
#include <storm_glm.h>

#include <array>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace storm::fx
{

inline constexpr int kMaxShadowLamps = 16;
// Lamps of a room past its shadow slots that light it without a shadow (LampShadows' plain slots): 3 vec4 each after
// the shadow slots' in u_fxLamps. The interior material programs take 208 vec4 of uniforms without them and GLES 3.0
// promises 224 (renderer_bgfx.uniform_budget checks every program): four leave 4 for what comes next.
inline constexpr int kMaxPlainLamps = 4;
inline constexpr int kMaxLampSlots = kMaxShadowLamps + kMaxPlainLamps;
// Metres: the faces' near plane. Sconces stand a few centimetres off their wall and candles 15-25 cm over their table:
// both must be in the map. The lamp's own holder is kept out by kLampHolderRadius instead.
inline constexpr float kLampShadowNear = 0.01f;
// Metres around the flame in which the still geometry casts nothing (the wick and the flame's own glow). The lamp's
// fixture (FindFixtures) casts nothing whatever its size; for a lamp whose fixture is not found this sphere is all.
// It ends before what the lamp stands on or hangs by (Fixture::clear).
inline constexpr float kLampHolderRadius = 0.12f;
inline constexpr int kLampGridCapacity = 8;    // lamps per cell of the lamp grid
inline constexpr float kLampFaceGuard = 1.18f; // field of view scale over 90°: of a face of 48 texels the 3.6
                                               // at each border, which the 5x5 filter of a point at the edge reads

// Light under half a step of an 8-bit picture (gamma space, per unit of the receivers' strongest gain): a lamp
// whose light at a pixel is below it is not filtered against its shadow there, and the parts of the room where all
// of its light is below it (beyond LampReach) neither list it in the lamp grid nor cast into its faces.
inline constexpr float kLampNegligible = 0.5f / 255.0f;
// The lamps flicker: their reach is taken for a colour this many times the one they have when it is measured.
inline constexpr float kLampReachHeadroom = 2.0f;

struct Lamp
{
    glm::vec3 position{0.0f, 0.0f, 0.0f};
    glm::vec3 color{1.0f, 1.0f, 1.0f}; // diffuse colour with the current intensity
    // Its shape (light_falloff.hpp, from the game light's range and attenuation): it lights nothing beyond `range`,
    // which is also the far end of its shadow faces.
    float range = 10.0f;
    float intensity = 1.0f;
    float core = 0.4f;
    float width = 0.0f; // LightShape::width
    AggregateRef aggregate;
};
LightShape ShapeOf(const Lamp &lamp);
// Metres from the lamp beyond which its light (its strongest colour channel times the gamma-space falloff, as the
// receivers add it) stays under `level`: 0 when it is under it everywhere, at most its range.
float LampReach(const Lamp &lamp, float level);
// What the camera shows, for the choice of lamps: where it stands, its axes, the tangents of its half fields of view,
// how far it looks for lamps (`sight`: from the eye to where a lamp's light begins) and, in an interior, the room's box
// (nothing beyond its walls is seen).
struct LampView
{
    glm::vec3 eye{0.0f, 0.0f, 0.0f};
    glm::vec3 forward{0.0f, 0.0f, 1.0f}, right{1.0f, 0.0f, 0.0f}, up{0.0f, 1.0f, 0.0f};
    float tan_x = 1.0f, tan_y = 1.0f;
    float sight = 40.0f;
    bool room = false;
    glm::vec3 lo{0.0f, 0.0f, 0.0f}, hi{0.0f, 0.0f, 0.0f};
};
// The view of a camera at `eye` (absolute world) from its view and projection matrices (row vectors, as a D3D device
// holds them).
LampView LampViewOf(const std::array<float, 16> &view, const std::array<float, 16> &projection, glm::vec3 eye);
// The part of a lamp's weight that does not depend on where the camera looks: a lamp beside or behind the camera still
// lights what the camera will see after a turn, and the slots do not trade at every turn of the camera.
inline constexpr float kLampOffView = 0.1f;
// How much `lamp` changes what the camera shows, nearness and strength in one number: the light it throws on a plane
// through it (its strongest channel's gamma-space light summed over the disc of radius `reach`) over the square of its
// distance from the eye, no nearer than half its reach (a lamp around the camera fills the picture whatever its
// distance), times the share of its lit sphere inside the room's box, times kLampOffView plus the rest times the share
// inside the view. 0: it lights nothing (`reach` 0), is outside the room or its light begins beyond the sight.
float LampScore(const Lamp &lamp, float reach, const LampView &view);
// A lamp takes a slot held by another only when its score is this many times the weakest holder's: two lamps of
// about the same weight do not trade a slot (each trade draws six still faces again) as the camera moves.
inline constexpr float kLampTakeOver = 4.0f;
// The slots' choice for one frame: of the lamps in `held` (holding a slot that is not fading out) those whose score is
// 0 are dropped; the others keep theirs; free slots of `slots` go to the best of the rest; then, best first, a lamp
// takes the slot of the weakest holder while its score is kLampTakeOver times that holder's. `take`: best first.
struct LampChoice
{
    std::vector<int> drop, take;
};
LampChoice ChooseLamps(std::span<const float> score, std::span<const int> held, int slots);

// A lamp's own fixture: the pieces of the still geometry (triangles joined by shared vertices or vertices at the same
// place) that hold its flames (a candlestick, a torch, a lantern's frame and glass, a chandelier, a sconce's arm) and
// what carries them (a lantern's post and arm, a chandelier's chain). They cast no shadow of that lamp: a flame sits
// in its own fixture, whose real light fills in the shadows of its bars. A piece holds a flame when
//   * the flame is inside its box (grown by kFixtureEnclose) and it is at most kFixtureEnclosing across, or
//   * it is slim (at most kFixtureSlim across in x or z, at most kFixtureWide in the other, at most kFixtureTall high)
//     and the flame is within kFixtureTouch of its box (a lantern whose glass has no collision hangs that far under
//     its arm);
// slim pieces touching those (within kFixtureGap) join, while the fixture stays at most kFixtureWide across in x and z
// and kFixtureTall high. A table under a candle, a wall behind a sconce, a beam over a lamp are no fixture: they are
// wide. `flames`: per lamp the positions of its flames.
//
// What is no fixture casts right up to the flame: `clear` is how far the flames are from the nearest such piece (but
// for a dish or a brazier, at most kFixtureDish across, that a flame burns over the middle of). A
// sphere around the flame that is left out of the shadows must end before it: through the hole it would cut in a
// table top 10 cm under a candle, the light falls on the floor at the table's legs and the rest of the top shadows
// the floor beyond.
inline constexpr float kFixtureEnclose = 0.05f;
inline constexpr float kFixtureEnclosing = 2.0f;
inline constexpr float kFixtureSlim = 0.4f;
inline constexpr float kFixtureTouch = 0.5f;
inline constexpr float kFixtureWide = 1.5f;
inline constexpr float kFixtureTall = 6.0f;
inline constexpr float kFixtureGap = 0.03f;
inline constexpr float kFixtureDish = 1.0f;
struct Fixture
{
    std::vector<uint32_t> triangles; // triangle numbers (index triple t is indices[3 t .. 3 t + 2]), ascending
    int pieces = 0;
    glm::vec3 lo{0.0f, 0.0f, 0.0f}, hi{0.0f, 0.0f, 0.0f}; // its box (pieces > 0)
    // Metres from its flames to the nearest piece too wide for a fixture (max: none within kFixtureTouch).
    float clear = std::numeric_limits<float>::max();
};
std::vector<Fixture> FindFixtures(std::span<const glm::vec3> positions, std::span<const uint32_t> indices,
                                  std::span<const std::vector<glm::vec3>> flames);

// How far the light of a lamp gets in every direction before the still geometry stops it: kLampSightFace x
// kLampSightFace directions per cube face, coarse and on the generous side. A lamp of the cellar lights nothing in the
// hall over it: told so, the lamp grid gives its first places in a cell to the lamps that do, and the slots go to the
// lamps whose light the camera can see.
class Occluders;
inline constexpr int kLampSightFace = 16;
struct LampSight
{
    glm::vec3 position{0.0f, 0.0f, 0.0f};
    // Metres to where the light ends, each the farthest of a direction and the ones around it.
    std::array<float, 6 * kLampSightFace * kLampSightFace> far{};
    // Points its light falls on, a little off their surfaces, and the lamp itself: the camera sees the light when it
    // sees one of them.
    static constexpr int kPoints = 25;
    std::array<glm::vec3, kPoints> lit{};
    // Bit k: the camera sees lit[k] (all: nobody has looked).
    uint32_t seen = (1u << kPoints) - 1;
};
// A lamp none of whose light the camera sees weighs this share of its score: it takes the slots and the places in the
// grid's cells that the others leave.
inline constexpr float kLampUnseen = 1e-3f;
// `ignore`: the triangles of its own fixture (ascending); `radius`: where the light ends by itself.
LampSight SeeFromLamp(const Occluders &still, glm::vec3 position, float radius, std::span<const uint32_t> ignore);
// The light may get to some point of the box lo..hi.
bool LightGetsTo(const LampSight &sight, glm::vec3 lo, glm::vec3 hi);

// Which lamps reach which part of the room: a grid of `cell`-sized cells over lo..hi holding up to kLampGridCapacity
// lamp numbers (index + 1, 0 = none; strongest at the cell first) per cell. `rgba` is a 3D RGBA8 image of
// 2 nx x ny x nz texels: the first four numbers of cell (x, y, z) at texel x, the other four at texel nx + x.
struct LampGrid
{
    int nx = 0, ny = 0, nz = 0;
    glm::vec3 lo{0.0f, 0.0f, 0.0f};
    glm::vec3 cell{1.0f, 1.0f, 1.0f};
    std::vector<uint8_t> rgba;
    int overflow_cells = 0; // cells reached by more lamps than they hold (the weakest there are left out)
    int max_lamps = 0;      // the most lamps over one cell
};
// `lamps`: range = the radius of its falloff; `reach`: per lamp, how far its light counts (LampReach; 0 = it is in
// no cell); `sight`: per lamp, where its light gets (null or none: everywhere within its reach) and whether
// it is seen at all. Cells are at least `cell` metres and at most max_cells per axis (larger rooms get larger cells).
LampGrid BuildLampGrid(std::span<const Lamp> lamps, std::span<const float> reach, glm::vec3 lo, glm::vec3 hi,
                       float cell, int max_cells_xz, int max_cells_y, std::span<const LampSight *const> sight = {});

// The light of a place around a point, from its baked vertex colours: a grid of cells over lo..hi, each holding the
// mean colour of the surfaces in and around it (cells without a surface take their neighbours'). It is the light a
// model standing there receives, which is what falls on level surfaces (floors, table tops: the baked colour of a
// floor is the light that reaches it from above and around); walls, which the bakes keep darker, count for a fifth
// of their area. `rgba` is a 3D RGBA8 image of nx x ny x nz texels, to be sampled with linear filtering.
struct RoomLight
{
    int nx = 0, ny = 0, nz = 0;
    glm::vec3 lo{0.0f, 0.0f, 0.0f};
    glm::vec3 cell{1.0f, 1.0f, 1.0f};
    std::vector<uint8_t> rgba;
};
// `colors`: one D3DCOLOR (0xAARRGGBB) per position. Cells are at least `cell` metres wide and `cell_y` high (a
// storey: the floor and what stands on it share a cell) and at most max_cells per axis.
// Empty (no rgba) when no surface lies inside lo..hi.
RoomLight BuildRoomLight(std::span<const glm::vec3> positions, std::span<const uint32_t> colors,
                         std::span<const uint32_t> indices, glm::vec3 lo, glm::vec3 hi, float cell, float cell_y,
                         int max_cells_xz, int max_cells_y);

// The triangles of a place by where they are, so the ones around a lamp are found without walking all of them (a lamp
// that takes a slot, a carried lantern every frame it moves): a grid of cells of `cell` metres over the triangles'
// bounds (at most kTriangleGridCells per axis; larger places get larger cells), each listing the triangles whose
// bounding box touches it.
inline constexpr int kTriangleGridCells = 48;
struct TriangleGrid
{
    std::array<int, 3> size{0, 0, 0};
    glm::vec3 lo{0.0f, 0.0f, 0.0f};
    glm::vec3 cell{1.0f, 1.0f, 1.0f};
    std::vector<uint32_t>
        first; // per cell (x fastest, then y, then z): where its list starts in `triangles`; one extra at the end
    std::vector<uint32_t> triangles;           // triangle numbers (index triple t is indices[3 t .. 3 t + 2])
    std::vector<std::array<glm::vec3, 2>> box; // per triangle: its bounding box (lo > hi: a triangle with a bad index)
    size_t count = 0;                          // triangles
};
TriangleGrid BuildTriangleGrid(std::span<const glm::vec3> positions, std::span<const uint32_t> indices, float cell);
// The triangles (as index triples of `indices`, in the order of `indices`) that can cast a shadow of a lamp at
// `center` lighting `radius` metres: those whose bounding box touches that sphere, but for the triangle numbers of
// `indices` in `skip` (ascending: the lamp's own fixture). Appended to `out`; `seen` is scratch memory the caller keeps
// between calls.
void TrianglesInSphere(const TriangleGrid &grid, std::span<const uint32_t> indices, glm::vec3 center, float radius,
                       std::vector<uint32_t> &out, std::vector<uint32_t> &seen, std::span<const uint32_t> skip = {});

struct CubeFace
{
    glm::vec3 forward, right, up;
};
// +X, -X, +Y, -Y, +Z, -Z.
const std::array<CubeFace, 6> &CubeFaces();

// World -> clip of `face` of a lamp at `position` (row-vector convention as bx; clip z / w = 0..1 over near..far),
// with the guard band. The renderer maps the clip square into the face's atlas tile (TileClip).
std::array<float, 16> LampFaceViewProj(glm::vec3 position, int face, float far_plane);

// True when a sphere may cover pixels of `face` (conservative: tested against the face's four side planes with the
// guard band, and in front of the lamp). Characters are drawn only into the faces they can shadow.
bool SphereInLampFace(glm::vec3 lamp, int face, glm::vec3 center, float radius);

// The still triangles of a lamp's faces, sorted into the faces their bounding sphere reaches (SphereInLampFace) and,
// within a face, into those that lie clear of the lamp's holder sphere and those that may reach into it (only these
// need the caster shader that discards fragments inside the holder: the others keep early depth testing).
// `triangles`: index triples into `positions`. Lists are concatenated into `indices`; list k = face * 2 + near
// runs from first[k] to first[k + 1] (index counts).
struct LampFaceLists
{
    std::vector<uint32_t> indices;
    std::array<uint32_t, 13> first{};
};
void SplitByLampFace(std::span<const glm::vec3> positions, std::span<const uint32_t> triangles, glm::vec3 lamp,
                     float holder, LampFaceLists &out);

// Atlas tiles: lamp slot s, face f -> tile s * 6 + f, `columns` x `rows` tiles of equal size. A tile in atlas
// coordinates measured from the top-left corner (0..1): x0, y0 and its size sx, sy.
struct AtlasTile
{
    float x0, y0, sx, sy;
};
AtlasTile LampAtlasTile(int slot, int face, int columns, int rows);
// Clip-space transform (row-vector) that maps a face's clip square onto its tile of the atlas render target (atlas
// clip y up, tile y0 from the top). Render into the tile with this after LampFaceViewProj and a scissor on the tile.
std::array<float, 16> TileClip(const AtlasTile &tile);

// The receiver side, as the shader computes it: the face and the atlas position from the top-left (sample at u = x,
// v = origin_bottom_left ? 1 - y : y). The value compared there is LampFaceDepth of the point's distance along the
// face's axis.
struct LampFaceSample
{
    int face;
    float x, y;
};
LampFaceSample LampFaceCoord(glm::vec3 lamp, glm::vec3 point, int slot, int columns, int rows);
// The depth a face stores for a point `major` metres along its axis (clip z / w of LampFaceViewProj, 0..1 over
// kLampShadowNear..far_plane); the receivers compute the same (ff_lamps.sh ffLampVisibility).
float LampFaceDepth(float major, float far_plane);
// What fs_ff_lamp_caster computes from a fragment at clip position (x, y, w) of a face (before the tile transform):
// its distance to the lamp, tested against the holder sphere.
float LampCasterDistance(float clip_x, float clip_y, float clip_w);

} // namespace storm::fx
