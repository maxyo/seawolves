// Graphics effects (renderer_bgfx/fx) as seen by the engine: options, the scene boundary and the per-frame
// inputs the renderer cannot observe through the D3D9-shaped shim. Game thread only.
//
// Presets: «Низкая» (0, the legacy image: no effect runs and the frame is composed exactly as
// before), «Средняя» (1), «Высокая» (2). The fx_* options are developer overrides (engine.ini); on desktop the player's
// graphics options (renderer/src/graphics_options.hpp) are made of them.
// What the device cannot do is switched off once, when the options are applied, and reported (log +
// EffectsReport::changes); nothing is lowered silently later.
#pragma once

#include "storm/environment/state.hpp"
#include "storm/render/effects_halo.hpp"
#include "storm/render/ship_wake.hpp"
#include "storm/render/sway.hpp"
#include "storm/fx/aggregate_light.hpp"
#include "storm/fx/interior_light.hpp"
#include "storm/fx/settings.hpp"
#include "storm/fx/sky_model.hpp"

#include <storm_glm.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace storm::shim
{
struct BaseTexture;
}

namespace storm::render
{

// One option as the engine reads it: from engine.ini (host) or the app's graphics preferences (Android),
// always an integer. Unknown names are an error in the report.
struct EffectsOption
{
    std::string name;
    int value = 0;
};

// Every option name with its meaning; `preset_default` = -1 means "use the preset's value".
struct EffectsOptionInfo
{
    const char *name;
    const char *values; // e.g. "0 off, 1 on" or "1, 2, 4"
};
const std::vector<EffectsOptionInfo> &EffectsOptionNames();

struct EffectsReport
{
    int preset = 0;                    // 0 Низкая, 1 Средняя, 2 Высокая
    std::string summary;               // the effective settings in one line
    std::string support;               // what the device supports (fx::Support::Describe)
    std::vector<std::string> changes;  // options the device cannot honour, switched off (one line each)
    std::vector<std::string> errors;   // unknown option names / values
    std::vector<std::string> disabled; // option names the settings screen must grey out on this device
    // The request does not draw yet: its shader programs are being linked (a few per frame) and its GPU self-test
    // run while the previous settings keep drawing. Becomes false at the Present that switches.
    bool pending = false;
    uint32_t prepared_programs = 0; // while pending: the request's programs prepared so far
};

// Applies `preset` and `options` (overrides). Safe before the device exists: the request is kept and
// constrained when the device is created. On a live device the previous settings keep drawing until the new ones
// are prepared (EffectsReport::pending); the device itself starts on «Низкая» and switches the same way.
// Returns the report of the request.
EffectsReport ConfigureEffects(int preset, const std::vector<EffectsOption> &options);
EffectsReport CurrentEffects();
// The preset drawing now (CurrentEffects().preset without the report's copy): cheap enough to ask every frame.
int CurrentEffectsPreset();
// Whether the settings to draw (the last request as the device can do it) are what `options` ask: applying them over
// those settings changes nothing.
bool EffectsHonour(const std::vector<EffectsOption> &options);
// Whether the device can draw what `options` ask over the current request (its support, fx::ConstrainSettings, and its
// anisotropy limit): false when it would draw something else. True before the device exists.
bool EffectsAllow(const std::vector<EffectsOption> &options);
// The facts of the running game the effects need (core's game profile), before the first ConfigureEffects.
struct EffectsGame
{
    // False for a game that ships its own texture maps: no normal, gloss or height map and no neural ×2 texture is
    // made or requested, whatever the texture_* options say (the settings screen does not offer them).
    bool generates_texture_maps = true;
    // The game profile's key (core GameProfileFacts::key): the game whose known data defects apply.
    std::string_view profile;
};
void ConfigureEffectsGame(const EffectsGame &game);
// A one-line notice for the player (Russian) when the GPU self-test switched a stage off on this device; empty
// when there is none. Each notice is returned once.
std::string TakeEffectsNotice();

// The 3D scene of this frame is complete; what follows is the legacy interface (Renderer::MakePostProcess,
// called by every interface before it draws). The post chain runs here, on the scene only.
void EffectsSceneComplete();

// The game's underwater screen wobble of this frame (script Render.SeaEffect, SeaEffectSize, SeaEffectSpeed), set by
// the renderer at the start of every frame. It is the legacy look and runs on every preset.
struct EffectsWobble
{
    bool on = false;
    float amplitude = 0.0f; // wave height, fraction of the picture size
    float phase = 0.0f;     // radians, advanced by the renderer at SeaEffectSpeed radians per second
};
void SetEffectsWobble(const EffectsWobble &wobble);

// The scene environment of this frame, set by the WEATHER entity every frame it runs. A frame without it has no sky
// (interiors): sun effects are off and the scene grade is the interior one. The scene camera is taken from the draws
// themselves (the last perspective draw into the game picture).
void SetSceneEnvironment(const environment::State &state);
// Draws the sky of the frame's environment into the current target with the device's current camera, behind what is
// already drawn: in the scene before its geometry and into the sea's reflection.
void DrawSky();
// The game's sun and moon sprites the drawn sky puts on its discs (bgfx::TextureHandle::idx, 0xffff: none, no disc),
// kept alive by the caller until it replaces them.
void SetSkyDiscs(uint16_t sun, uint16_t moon);
// A game's textured cloud layers for the drawn sky (a base layer without cubes: clouds from noise), kept alive by the
// caller until it replaces them.
void SetSkyClouds(const fx::CloudLayers &layers);
// A game's baked cloud files for the drawn sky (base, upper, rain; an empty path: none), read by the renderer when
// they change (fx::Sky::SetCloudFiles).
void SetSkyCloudFiles(const std::array<std::filesystem::path, 3> &files);
// The drawn sky's clear-sky mean over the whole sphere (linear, on the display's scale), for fog that takes the sky's
// colour (fx::SkyState::mean).
glm::vec3 SkyMean();
// The drawn sky round the horizon under its haze (linear, on the display's scale; fx::SkyState::horizon).
glm::vec3 SkyHorizon();
// The scene's fill light of this frame's environment with the drawn sky's part in it (linear, scene units).
glm::vec3 SceneAmbient();
// The last environment's wind: its direction (x, z), speed and gusts' gain (environment::State).
struct SceneWindState
{
    glm::vec2 dir{0.0f, 1.0f};
    float speed = 0.0f, gust = 1.0f;
};
SceneWindState SceneWind();
// The last environment's share of each period of the day (environment::State::periods).
std::array<float, 4> ScenePeriods();
// How hard it rains in the last environment, 0..1 (environment::State::rain).
float SceneRain();
// The daylight of the rooms' window beams at a place of the world in the last frame, 0..1 (fx::WindowRayAt).
float WindowRayLight(const glm::vec3 &at);

// While CurrentEffectsWorld().lens_flare: how much of the sun the camera sees this frame (0..1: SUNGLOW's traced
// visibility past terrain, buildings and sails, with its fade at the horizon), and how strong the flare ghosts are
// (0..1: the weather's Sun.Flare and SUNGLOW's fade as the sun leaves the view). The fx sun glare is drawn with
// them; a frame without the call has no glare.
void SetEffectsSunGlare(float glare, float ghosts);

// The widest sun penumbra the game's data asks for (radius, metres: scene_data::SunShadows); none: the game has no
// such data. With it the preset with filtered sun shadows gives the place's still geometry the tent edge of the moving
// casters (renderer_bgfx README, "Sun shadows").
void SetEffectsSunPenumbra(std::optional<float> widest);

// The technique block CTechnique executes (lower case), nullptr when its passes are closed. The per-pixel lighting
// picks the material from it (characters, sails, ...).
void SetEffectsTechnique(const char *name);

// A game's own material for one object of a model (the material file beside the model, scene_data::ModelMaterial),
// set before the object's draws and cleared (null) after them. Its draws take the material programs (renderer_bgfx
// README, "Materials") on every preset: stage 0's texture is the albedo, stage 1's on the second texture coordinates
// the occlusion with `occlusion_uv1`; the technique's texture stage operations do not apply. The maps are textures of
// the renderer; normal and rma maps are declared with DeclareMaterialMap.
// The layers of a layered material: per kind (albedo, rma, normal) the game files of the layers r, g, b (resolved
// paths; empty: the game has none, and the base shows through where that layer would be). Kept by the models that
// draw it (one set for the same files); its texture arrays are made the first time a draw needs them (renderer_bgfx
// README, "Materials").
enum class EffectsLayerKind : uint8_t
{
    Albedo,
    Rma,
    Normal,
    PaintedColour, // a painted ground's slots and roads: colour, and in alpha the height, a road's edge mask
    PaintedNormal, // the normal's x, y, the roughness and the occlusion
};
inline constexpr size_t kEffectsLayerKinds = 5;
// One layer's file; `alpha`: another file whose red is its alpha (empty: its own).
struct EffectsLayerFile
{
    std::string file, alpha;
    auto operator<=>(const EffectsLayerFile &) const = default;
};
using EffectsLayerFiles = std::array<std::array<std::string, 3>, 3>; // [kind][layer]
class EffectsLayerSet;
// `skipped_levels`: the top mip levels the renderer skips of every texture (the texture quality).
std::shared_ptr<EffectsLayerSet> MakeEffectsLayerSet(const EffectsLayerFiles &files, uint32_t skipped_levels);

// A ground painted in slots (scene_data::TerrainPaint), its vertices render::PaintedVertex: the layers they name, first
// the slots drawn on the model's own coordinates, then those on the world's x, z, then those on the three world planes
// (the world with x mirrored, as it was painted), then the roads' materials.
struct EffectsPaintedGround
{
    static constexpr size_t kSlots = 16;
    std::vector<EffectsLayerFile> colour, normal; // of every layer
    uint8_t first_world = 0, first_triplanar = 0, first_road = 0;
    std::array<float, kSlots> scale{};     // of the slots' coordinates: repeats per unit of uv, per metre
    float height_strength = 0.0f;          // 0..1
    std::shared_ptr<EffectsLayerSet> maps; // MakeEffectsPaintedMaps
};
// The set of its `colour` and `normal`, shared by the grounds of the same files.
std::shared_ptr<EffectsLayerSet> MakeEffectsPaintedMaps(const EffectsPaintedGround &ground, uint32_t skipped_levels);

// A tree's material look (src/libs/foliage Settings::Look, the land's or the island's).
struct EffectsFoliageLook
{
    float brightness = 1.0f, saturation = 1.0f, contrast = 1.0f, ao_strength = 1.0f, roughness_scale = 1.0f,
          normal_strength = 1.0f, transmission = 0.0f, mip_bias = 0.0f;
    // The later look (Settings::Look::shade_ao_strength): ao_strength is then the leaves' occlusion in the sun and this
    // one's in the shade; `crown_strength` of the leaves' colour is `crown_color` at their own luminance.
    std::optional<float> shade_ao_strength;
    std::array<float, 3> crown_color{};
    float crown_strength = 0.0f;
};

// How an object's foot takes the ground's material where it meets it (Caribbean Legend's terrain blending,
// scene_data::TerrainBlending): within `height` metres of the ground (varied by `noise`), at most `strength`, down to
// `depth` metres under it; the ground's colour keeps the object's own luminance by `preserve_luminance`.
struct EffectsTerrainBlending
{
    float height = 0.45f, strength = 0.8f, noise = 0.25f, depth = 0.15f, preserve_luminance = 1.0f;
};

struct EffectsSurfaceMaterial
{
    shim::BaseTexture *normal = nullptr; // tangent space: x, y in R, G; y along the texture's v
    bool normal_y_against_v = false;     // y points against v (maps made for v up)
    shim::BaseTexture *rma = nullptr;    // R roughness, G metal, B occlusion
    // No rma map: the normal map also holds the roughness in B and the metal in A, and the albedo's alpha the
    // occlusion (DeclareOcclusionAlpha); the material is opaque.
    bool packed_normal = false;
    shim::BaseTexture *emission = nullptr;   // colour, encoded as the albedo
    float roughness = 1.0f, metallic = 0.0f; // without an rma map
    float emission_strength = 0.0f;          // the emission map's, times the environment's emission
    // Stage 0's coordinates: uv * xy + zw (an atlas region; the other maps keep the model's).
    std::array<float, 4> albedo_uv{1.0f, 1.0f, 0.0f, 0.0f};
    bool occlusion_uv1 = false;
    bool vertex_occlusion = false;   // the second texture coordinates' u is the ambient's occlusion (0..1)
    bool two_sided = false;          // drawn without culling: a back face is lit as the side the viewer sees
    bool point_shadow = true;        // casts the lamps' shadows (Caribbean Legend: a lamp's own fixture does not)
    bool shore_wetness = false;      // wetted by the sea where it reaches (EffectsSeaFrame::shore_wetness)
    bool characters_wetness = false; // a character's: wet up to where it waded (SetEffectsCharacterWater)
    // Ground the blending objects take their material from (scene_data::TerrainSource); and an object that blends
    // into the ground (none: it does not), a static plain one: a layered or skinned material never has it.
    bool terrain_source = false;
    std::optional<EffectsTerrainBlending> terrain_blending;
    // Running water (renderer_bgfx README, "Rivers"), drawn blended: a strip whose vertices carry its flow, or a plain
    // one that runs at river_flow along its first coordinates' v (0: the vertices carry it).
    bool river = false;
    float river_flow = 0.0f;
    // A layered material (with `layers`): the base (stage 0, the maps above) and the layers blended by the mask's R,
    // G, B on the second texture coordinates, which then hold no occlusion.
    EffectsLayerSet *layers = nullptr;
    shim::BaseTexture *layer_mask = nullptr;
    std::array<float, 4> layer_tiling{1.0f, 1.0f, 1.0f, 1.0f}; // base, r, g, b: times the first texture coordinates
    float normal_strength = 1.0f;
    const EffectsPaintedGround *painted = nullptr; // a painted ground (null: none); its maps are all of the material
    // A puddle (both or neither): where its mask (R, on the first texture coordinates) passes the rain's threshold the
    // ground is under water whose normal map this is (renderer_bgfx README, "Materials").
    shim::BaseTexture *puddle_mask = nullptr, *puddle_normal = nullptr;
    const EffectsHalo *halo = nullptr; // the object's lamp glow (null: none)
    // A tree (both or neither; no emission then): its look and its subsurface map (colour, encoded as the albedo, and
    // in alpha the ambient's occlusion); the normal map's alpha is its gloss.
    const EffectsFoliageLook *foliage = nullptr;
    shim::BaseTexture *subsurface = nullptr;
};
void SetEffectsSurfaceMaterial(const EffectsSurfaceMaterial *material);
// A game's own normal map for the lit draws of a legacy technique that follow (Caribbean Legend's sail canvas: its
// texture library's sail preset): their relief on stage 0's coordinates, where a derived relief would lean their
// normal (renderer_bgfx README, "Lighting"); null: none. Declared with DeclareMaterialMap.
void SetEffectsGameRelief(shim::BaseTexture *normal);

void SetEffectsSway(const EffectsSway *sway);
// A texture the game ships as a material's normal or rma map: its mips are averaged as numbers, not as colour.
// Before its first draw (one drawn as colour first keeps its colour mips: an error names it).
void DeclareMaterialMap(shim::BaseTexture *texture);
// A texture the game ships as a material's emission: its colours stay readable for MeasureHaloSurface. Before its
// first draw, which may drop them.
void DeclareEmissionMap(shim::BaseTexture *texture);
// A colour texture whose alpha is the material's occlusion (EffectsSurfaceMaterial::packed_normal): no pass cuts or
// tests by it.
void DeclareOcclusionAlpha(shim::BaseTexture *texture);
// What shines of a lamp of these triangles whose material has the declared emission map `texture`
// (fx::MeasureHaloSurface). False: the map's colours cannot be read.
bool MeasureHaloSurface(shim::BaseTexture *texture, std::span<const fx::HaloTriangle> triangles,
                        std::optional<fx::HaloSurface> &surface);

// Renderer, whenever its camera moves: the game's Renderer keeps the device camera-relative (the D3D view has no
// translation; every world matrix and D3D light is shifted by minus the camera position, for float precision far
// from the origin). `origin` is that camera position: absolute world = device world + origin. Every effect that meets
// absolute world data (the location's geometry, lamps, dynamic lights, lightmaps) converts with it.
void SetEffectsWorldOrigin(const glm::vec3 &origin);
// Renderer, whenever it sets its camera: the device view of the camera (camera-relative, as the device's world:
// SetEffectsWorldOrigin) and the camera's origin, the absolute position of the device world's origin. The effects that
// place the sun on the screen use the view, not the scene's last draw's, which may be one in camera space (an identity
// view, which also moves the device world's origin); the temporal anti-aliasing's motion vectors use both.
void SetEffectsCameraView(const glm::mat4 &view, const glm::vec3 &origin);
// Where the place stands in the world of its surroundings (the sea, the sky, the land behind), from the scene's world
// to theirs, rotation and translation: a location on a rocking deck moves on the sea while its own world stands still.
// None: one world. What draws the surroundings takes their view (renderer/include/environment_view.hpp), and the sun on
// the screen is the sky's.
void SetEnvironmentFrame(const std::optional<glm::mat4> &frame);
bool EnvironmentMoves();
// The surroundings' view of a view of the scene's world.
glm::mat4 EnvironmentViewOf(const glm::mat4 &view);
// GEOM, around the draws of one level of a mesh LOD cross-fade: `progress` 0..1 of the fade, the level coming in or
// going out; each covers its share of an 8x8 dither (ff_finish.sh). Progress < 0: the draws that follow are whole.
void SetEffectsLodFade(float progress, bool incoming);

// The actual controlled character/main ship, in absolute world coordinates: prioritises pending texture generation.
// Separate from the camera (third-person, dialogue and free-camera views must not move the priority anchor).
// `owner` is identity only; clearing an old owner must not clear its replacement's position. On land the main
// character's ship moored in the port also reports: the controlled character outranks it (`role`).
enum class EffectsPlayerRole : uint8_t
{
    Ship,
    Character,
};
void SetEffectsPlayerPosition(const glm::vec3 &position, const void *owner, EffectsPlayerRole role);
void ClearEffectsPlayerPosition(const void *owner);

// The legacy sea (Sea2), every frame it draws, before its draws: the hulls on it this frame, which leave their
// wakes (Settings::sea_wakes) and which the sea's reflections follow.
struct EffectsWaveSource
{
    // The hull's waterline this frame: kHullStations stations evenly spaced from `stern` to `stem` (metres along
    // `forward` from `position`), each with the waterline's centre offset to the side (towards (-forward z, forward x))
    // and its half beam there.
    static constexpr int kHullStations = 8;
    uint64_t identity = 0;                    // stable entity id
    glm::vec3 position{};                     // absolute world: the ship's origin
    std::array<float, 2> forward{0.0f, 1.0f}; // unit heading in x, z
    float half_length = 0.4f;                 // metres: half the waterline's length
    float half_width = 0.4f;                  // the largest half beam at the waterline
    float stern = -0.4f, stem = 0.4f;
    std::array<float, kHullStations> station_side{};
    std::array<float, kHullStations> station_half{};
    float speed = 0.0f;  // m/s over the water along `forward`
    bool player = false; // the player's own ship (a game's FFT ship wake is centred on it)
};
// Caustics on what lies under a place's water (a game's FFT caustics, in a location): its settings (scene_data
// FftCaustics), the water's still level (world y), the clock (seconds) and the pattern (bgfx::TextureHandle::idx of the
// game's Water_Caustics.dds, kept alive by the sea). `bed`: the place's shallows (scene_data FftShallowWater) colour
// the light that reaches what lies under them, with or without the pattern.
struct EffectsBedLight
{
    glm::vec3 loss{};   // halvings of each channel per metre of the light's way down
    float limit = 0.0f; // the depth the shallows end at (metres)
    float sun = 0.0f, sky = 0.0f, caustics = 0.0f;
};
struct EffectsCaustics
{
    float intensity = 0.0f, world_size = 0.0f, speed = 0.0f, depth_fade = 0.0f, cutoff = 0.0f, softness = 0.0f;
    float shore_depth = 0.0f;
    float water_level = 0.0f;
    double time = 0.0;
    uint16_t pattern = UINT16_MAX;
    std::optional<EffectsBedLight> bed;
};

// The sea wetting a place's shore materials (EffectsSurfaceMaterial::shore_wetness; a game's fft_shore_wetness_*,
// scene_data FftShoreWetness): the water's still level (world y) and the game's numbers.
struct EffectsShoreWetness
{
    float water_level = 0.0f;
    float speed = 0.0f, drying = 0.0f, film_drying = 0.0f, darkening = 0.0f, roughness = 0.0f, edge = 0.0f;
};

// The sea wetting the characters who wade (EffectsSurfaceMaterial::characters_wetness; a game's characters_wetness_*,
// scene_data FftCharactersWetness).
struct EffectsCharactersWetness
{
    float speed = 0.0f, drying = 0.0f, darkening = 0.0f, roughness = 0.0f, edge = 0.0f;
};

// The sea's surface height around the camera in a location (the shore's wetness history): the sea asks for it with
// the still level; the renderer draws it at the sea's first draw of the frame (effects/sea_height.hpp) and fills the
// rest in its copy of the frame. The texture (bgfx::TextureHandle::idx, R16F, kept by the renderer) holds the
// surface's height above `level` (metres, shore waves included; 0 where no water reaches) over the square from
// (origin_x, origin_z) (absolute world, its smallest x and z) to `side` metres beyond: uv = (x - origin_x, z -
// origin_z) / side. UINT16_MAX: not drawn this frame (a device without R16F targets, the sea displaced on the CPU).
struct EffectsSeaHeight
{
    float level = 0.0f;
    float origin_x = 0.0f, origin_z = 0.0f, side = 0.0f;
    uint16_t texture = UINT16_MAX;
};

// The sea's mirror drawn this frame (src/libs/sea README, "Reflection"): the scene seen from the camera mirrored in the
// still water, which the sea's pixel program reads along a reflected ray where it is in the mirror's frame.
struct EffectsSeaMirror
{
    uint16_t texture = UINT16_MAX; // bgfx texture
    // Its depth (bgfx texture, 0..1 by `rows`; UINT16_MAX: none to read): the water judges by it what the mirror shows
    // (an object or the sky) and how far behind the water an object stands.
    uint16_t depth = UINT16_MAX;
    // ClipRows (storm/render/mirror_camera.hpp) of the projection and view the mirror is drawn with.
    std::array<glm::vec4, 4> rows{};
    // The share of its half width and half height beyond the view's own reflected rays: it fades out over it.
    glm::vec2 margin{};
};

// The water running up a beach and back (a game's fft_swash_* settings, scene_data FftShoreSwash): what the
// renderer's swash chart (effects/swash_chart.hpp) takes from the sea. The ground is the shore's (sea::ocean::Shore::
// Ground): `grid` x `grid` heights (world y, rows along z; kNoGround where there is none) over the square from
// (origin_x, origin_z) to `side` metres beyond; `revision` changes when the sea built it anew.
struct EffectsSwash
{
    static constexpr float kNoGround = -65504.0f;
    float level = 0.0f;    // the still water's height (world y)
    float opacity = 0.0f;  // fft_swash_opacity
    float lifetime = 0.0f; // fft_swash_lifetime (seconds): the foam's decay
    float reach = 0.0f;    // swash_draw_distance (metres from the camera)
    // The foam sheet on the water: water_foam_amount, water_foam_scale (metres of its pattern), water_foam_normal (its
    // relief's strength), contact_width (the rim at the waterline); its pigment (the hour's shore foam colour times
    // its brightness, lit by the sky and the sun).
    float foam_amount = 0.0f, foam_scale = 1.0f, foam_normal = 0.0f, contact_width = 0.0f;
    glm::vec3 pigment{};
    std::shared_ptr<const std::vector<float>> ground;
    int grid = 0;
    double origin_x = 0.0, origin_z = 0.0;
    float side = 0.0f;
    uint64_t revision = 0;
};

struct EffectsSeaFrame
{
    glm::vec3 vertex_origin{}; // absolute world of the sea vertices' origin (the sea's camera offset)
    glm::vec3 camera{};        // absolute world
    // Absolute world point on the water the camera looks at (at most some tens of metres away): the wakes' target
    // is centred there, so the ship the camera follows stays well inside it.
    glm::vec3 focus{};
    float dt = 0.0f; // game seconds since the previous frame (0 while paused)
    std::span<const EffectsWaveSource> sources;
    // The foam lace pattern of the surf and the ships' crests (bgfx::TextureHandle::idx of the game's foam_pattern2.dds
    // or the one the sea made in its place), kept alive by the sea.
    uint16_t foam_lace = UINT16_MAX;
    std::optional<EffectsCaustics> caustics;                    // none: no caustics this frame
    std::optional<EffectsShoreWetness> shore_wetness;           // none: the shore stays dry this frame
    std::optional<EffectsCharactersWetness> characters_wetness; // none: the characters stay dry this frame
    std::optional<EffectsSeaHeight> height;                     // none: not asked for (not a location)
    std::optional<EffectsShipWake> ship_wake;                   // none: the sea's settings have no ship wake
    std::optional<EffectsSwash> swash;                          // none: no swash this frame
    std::optional<EffectsSeaMirror> mirror;                     // none: the reflection cube alone
    // The plane no point of the surface in view rises above (absolute world; xyz its unit normal, w; the side under it
    // positive), from `camera` along `look`. None: the camera is among the waves.
    std::optional<glm::vec4> lid;
    float crest = 0.0f;                     // with `lid`: no point of the surface in view is higher (absolute world)
    static constexpr float kLidTurn = 0.2f; // the camera may turn this far (radians) from `look` under the same lid
    glm::vec3 look{};                       // the camera's (unit length)
};
void SetEffectsSeaFrame(const EffectsSeaFrame &frame);
// A face (0..5, D3D order) of the sea's reflection cube was just drawn into the current target with its depth (near and
// far its projection's planes): the water look's reflection reads that depth (objects or sky, and how far behind the
// water an object stands).
void SeaReflectionFaceDrawn(int face, float near_plane, float far_plane);
// The bgfx texture of the depth the current render target draws into, as the draws so far left it (UINT16_MAX: none):
// the sea's mirror hands it to the water look.
uint16_t CurrentDepthTexture();

// The character whose draws follow (set before them, null after): its stable identity, its feet's height and its own
// (world y, metres) and the water's height where it stands (world y; below its feet when it is on dry land). The
// renderer keeps each character's wetness over its height as the game's engine does (EffectsSeaFrame::
// characters_wetness): it rises where the water reaches and dries after.
struct EffectsCharacterWater
{
    uint64_t identity = 0;
    float feet = 0.0f, height = 0.0f;
    float water = 0.0f;
};
void SetEffectsCharacterWater(const EffectsCharacterWater *water);

// Point lights of this frame that no baked vertex colours contain (lanterns and torches carried by characters), world
// space, D3DLIGHT9 attenuation. Static location geometry, drawn with its baked colours, is lit only by these; the
// nearest to the camera cast shadows (fx_lamp_moving). A frame without the call has none.
struct EffectsPointLight
{
    glm::vec3 position{};
    glm::vec3 color{};
    float range = 10.0f;
    float att0 = 0.0f, att1 = 0.0f, att2 = 1.0f;
    fx::LightProfile profile; // the type's own (zero width: none), in place of the attenuation
};
void SetEffectsDynamicLights(std::span<const EffectsPointLight> lights);

// The glows of this frame's lights whose type has one (Caribbean Legend's lights.ini "PointLight" types), seen by the
// current camera: `centre` absolute world. Called by the location's lights while the scene draws (Lights::Realize);
// drawn when the frame's world is complete.
void DrawEffectsHalos(std::span<const EffectsHalo> halos);
// The light types (lights.ini sections) the place's schedule leaves unlit this frame: a lamp object whose prefab names
// such a type (EffectsHalo::group) shows no glow. Set by the location's lights every frame; none: every type lit.
void SetEffectsUnlitLightTypes(std::span<const std::string> types);

// A short-lived light at a shot or a blast, `position` absolute world (game thread, at the event).
// The renderer gives it its kind's colour, range and envelope (fx/light_set.hpp FlashProfileOf: a ~30 ms rise, a
// 0.15..0.4 s decay), lights lit and baked draws with it per pixel without a shadow, and keeps the strongest ones near
// the camera up to the preset's cap (Средняя 4, Высокая 8; option fx_flash_lights), fading those it drops. Ignored
// while CurrentEffectsWorld().flash_lights is false («Низкая»: the original game has no such lights).
enum class EffectsFlashKind : uint8_t
{
    Gunshot,       // pistol or musket ("gunfire" particles)
    Cannon,        // a cannon of a ship or a fort
    BallBlast,     // a ball bursting ("blast")
    Explosion,     // powder keg, blown cannon, quest explosion ("blast_inv", "town_explodion")
    ShipExplosion, // a ship blowing up ("ShipExplode")
};
void EffectsFlash(EffectsFlashKind kind, const glm::vec3 &position);

// Raw immutable metadata is shaped by the renderer, using the current settings.
std::shared_ptr<const fx::AggregateSnapshot> ShapeEffectsAggregates(fx::AggregateSnapshot snapshot);
bool EffectsAggregateLightsAvailable();
void SetEffectsLightAggregate(uint32_t index, const fx::AggregateRef &ref);
// Location, every frame it draws: its still lamps (lights.ini at its locators, grouped into fixtures). The ones
// around the camera relight the location per pixel, each with its shadow (fx_lamp_shadows).
void SetEffectsAggregateLamps(std::shared_ptr<const fx::AggregateSnapshot> snapshot);
// Authoritative location components, already grouped before receiver budgets. Keep every original flame
// with its exact component index for fixture self-shadow exclusions; do not reconstruct it from a centroid radius.
struct EffectsLampFlame
{
    glm::vec3 position{};
    uint32_t component = 0;
};

// Location, once it is loaded: its still geometry as it is drawn (world space, triangle list), for everything the
// effects cast or bake from it: the lamps' shadows, the room light, the place's probes (its visibility volume, in an
// interior the ambient-occlusion volume; read from the cache or baked on the bake threads). When leaving: an empty one.
struct EffectsLocationGeometry
{
    std::string_view name; // names it in the log
    std::span<const glm::vec3> positions;
    // One D3DCOLOR per position: the baked lighting (in an interior it is the light its lit models stand in).
    std::span<const uint32_t> colors;
    // The first texture coordinates per position, and the runs of `indices` drawn with one texture: where a texture's
    // alpha cuts holes (foliage, nets, gratings) the shadows and the occlusion have them too. Indices outside every
    // run count as solid.
    std::span<const std::array<float, 2>> uvs;
    std::span<const uint32_t> indices;
    struct Surface
    {
        uint32_t first_index = 0, index_count = 0;
        shim::BaseTexture *texture = nullptr; // alive during the call: the effects hold what they keep of it
    };
    std::span<const Surface> surfaces;
    // What the place is: most of where one walks lies under a roof (measured by the location from its walk patch
    // and collision data; rooms, caves, a ship's hold and cabins, whatever the scripts say of its weather).
    // room_lo..room_hi is then the box one walks in, with room for the walls and the ceiling: the room light and the
    // place's probes are laid over it (the geometry may reach far beyond and only occludes there). What a pixel gets of
    // the sun, the sky and the room's occlusion is decided per pixel by the visibility volume, not by this.
    bool interior = false;
    glm::vec3 room_lo{}, room_hi{};
    // Points on the floor where one walks (from the walk patch, a few hundred): the AO volume is measured against
    // what that floor sees, so a narrow place does not go dark as a whole.
    std::span<const glm::vec3> walk;
    // The game's own interior light (fx::InteriorLight: its files beside the models), alive during the call; null
    // when the place ships none.
    const fx::InteriorLight *interior_light = nullptr;
    // Outdoors: the ground one walks on (the walk patch), three corners a triangle. The place's probes are laid over
    // it: the geometry may be a whole island, one part of which is the town.
    std::span<const glm::vec3> ground;
    // The still models without collision (triangle list): the lamps ask what their flames stand on, a tavern's tables
    // among it. They cast as the draws they are, every frame; nothing is baked from them.
    std::span<const glm::vec3> loose_positions;
    std::span<const uint32_t> loose_indices;
};
void SetEffectsLocationGeometry(const EffectsLocationGeometry &geometry);
// The loaded location's geometry is reported and one walks in it under the open sky, whatever the scripts call it.
bool LocationIsOutdoors();
// The foliage of a land place on «Высокая»: its trees as still casters of the sun's static layer (positions, uvs,
// indices and the surfaces whose texture cuts holes; the other fields are not read). An empty one: none.
// `shadow_distance`: how far from the shadowed region's centre the game wants its trees' shadows (metres); past the
// region the static layer then reaches that far.
void SetEffectsFoliageCasters(const EffectsLocationGeometry &geometry, float shadow_distance);

// SHIP_LIGHTS, every frame at sea, after the ships have moved and before the first of them is drawn: the ships that
// carry lit lanterns and those lanterns (world space, where the ships are drawn in this frame, with this frame's
// flicker; not the flashes of the cannons). The nearest to the camera take the lamp slots of the lights that
// move (fx_lamp_moving). A lantern stands still on its ship, so the shadows of the ship itself (hull, masts, deck)
// are drawn once into faces in the ship's own space and stay while the ship sails; the crew, the sails and other
// ships cast every frame. A frame without the call has none.
struct EffectsShip
{
    uint64_t id = 0;               // names the ship while it lives (not 0)
    std::array<float, 16> world{}; // ship space -> absolute world (row vectors), rigid
    uint64_t signature = 0;        // changes when the ship's still geometry does (a mast falls, the lanterns change)
};
struct EffectsShipLight
{
    EffectsPointLight light;
    uint64_t ship = 0; // an EffectsShip::id of the same call
    glm::vec3 local{}; // the lantern in the ship's space
};
void SetEffectsShipLights(std::span<const EffectsShip> ships, std::span<const EffectsShipLight> lights);
// True when one of the ship's lanterns holds a slot and the effects do not have the ship's still geometry of this
// signature: the ship then reports it (SetEffectsShipGeometry) before the frame draws.
bool EffectsShipGeometryWanted(uint64_t ship, uint64_t signature);
// The ship's still geometry in its own space (triangle list; uvs and surfaces as in EffectsLocationGeometry, the
// textures alive during the call). Empty: it could not be read; the ship casts nothing still.
struct EffectsShipGeometry
{
    std::span<const glm::vec3> positions;
    std::span<const std::array<float, 2>> uvs;
    std::span<const uint32_t> indices;
    std::span<const EffectsLocationGeometry::Surface> surfaces;
};
void SetEffectsShipGeometry(uint64_t ship, uint64_t signature, const EffectsShipGeometry &geometry);
// The ship's model is drawn inside a render::ShadowCasterStill of its id (storm/render/shadow_casters.hpp): it is in
// the cached faces of the ship's own lanterns and casts every frame only for other lights.

// Location, once an outdoor location is loaded: its lightmapped triangles (the still models with a shadow.tga
// lightmap: world positions, lightmap texture coordinates, triangle list, the lightmap of each triangle) and those
// lightmaps (one mip level of each, as stored: DXT1/3/5, and the game's texture of it). On Средняя / Высокая our own
// lightmaps take their place in the draws: the sun's shadows of the hour and the sky's occlusion from the place's
// still geometry (SetEffectsLocationGeometry), in the game lightmaps' tone (effects/town_light.hpp). Interiors and when
// leaving: empty.
struct EffectsLightmap
{
    uint32_t width = 0, height = 0;
    std::array<char, 4> format{}; // the .tx format tag: 'D','X','T','1' / '3' / '5'
    std::vector<uint8_t> data;
    shim::BaseTexture *texture = nullptr; // the game's texture of this lightmap (alive while the location is)
};
void SetEffectsLightmaps(std::string_view name, std::span<const glm::vec3> positions,
                         std::span<const std::array<float, 2>> uvs, std::span<const uint32_t> indices,
                         std::span<const uint32_t> triangle_lightmap, std::span<const EffectsLightmap> lightmaps);

// The texture's name and the game file it was loaded from (Renderer::TextureLoad, after its levels are filled). Stone,
// wood, plaster and ground textures and grey height ("bump") textures get a normal map for the per-pixel lighting's
// relief (fx_light_normal_map, fx/normal_map.hpp, src/effects/relief_generator.hpp). An empty `file`: a texture that
// is no .tx file, which the relief and the ×2 do not read.
void SetEffectsTextureSource(shim::BaseTexture *texture, const char *path, const std::filesystem::path &file);

// Relief maps (fx/relief_store.hpp): made by PBRify's models in the game process the first time a texture needs one,
// and the height maps the game derives; kept in `directory`. Before the first texture is loaded.
struct ReliefConfig
{
    std::filesystem::path directory;
    std::filesystem::path textures; // the game's RESOURCE/Textures (the generator reads the texture files)
    // Reads a model file by its name (src/libs/relief/model/README.md, relief.hpp kModelFiles: the ncnn graphs). Null:
    // no maps are made (logged); textures without one get no relief.
    std::function<std::vector<uint8_t>(const char *file)> model;
    // The neural ×2 textures (fx/upscale.hpp), derived like the maps: in the cache root too.
    std::filesystem::path upscale_directory;
};
void ConfigureRelief(const ReliefConfig &config);
// The neural ×2 textures have settled (effects/upscale.hpp): with the option on, the last residency plan found every
// texture it chose resident at ×2 (none still being read, uploaded or made). The scene sweep reports it with each
// variant's capture and waits for it when the variant asks (wait=upscale).
bool UpscaleSettled();
// Whether this device can show the neural ×2 textures («Апскейл текстур ×2»): unknown until the renderer read
// the GPU's caps and the upscale directory (the first texture); unsupported without ETC2 or BC textures (the ×2 would
// be held uncompressed).
enum class UpscaleSupport
{
    Unknown,
    Supported,
    Unsupported,
};
UpscaleSupport UpscaleAvailability();
// A bake (town light, visibility, bounce, AO volume, far LOD) is queued or running (fx/bakes.hpp). Reported, and waited
// for on request, by the scene sweep (wait=bakes).
bool BakesBusy();
// Before the renderer goes: stops the generator (the texture in progress is abandoned, its map made next time).
void ShutdownRelief();
// Any thread, the system low on memory (Android onTrimMemory / onLowMemory): the relief's models are released after
// the texture in progress and the GPU's Vulkan instance closed (logged); they load again when work comes.
void TrimRelief();
// Game thread, the system low on memory: releases the render targets nothing draws into now (post-chain passes not
// in use, the interface's idle layers and texture-job targets); they are made again by their next use. Logged with
// the bytes, which it returns.
uint64_t ReleaseIdleRenderTargets();
// Main thread: holds the background work, the relief generation and the ray bakes, while `why` is not null (the
// automatic graphics preset measures the GPU); null releases it. Work already started finishes its piece: a relief
// map in progress is made to its end (BackgroundWorkBusy), a bake stops at its next piece. Logged on change.
void HoldBackgroundWork(const char *why);
// A relief map (or the list of the game's relief textures) is being made now.
bool BackgroundWorkBusy();
// The device's heat as the thermal lines log it (status, headroom now and ahead, battery temperature, the load).
std::string ThermalReading();
// The relief maps of the loaded textures (the "effects relief:" line's counts); a scan of every entry, for the bench.
struct ReliefMaps
{
    uint32_t resident = 0;  // normal maps uploaded
    uint32_t materials = 0; // of them with their material texture (height, gloss)
    uint32_t waiting = 0;   // textures a draw read whose map is still being made or requested
    bool working = false;   // the generator prepares a texture now
    std::string paused;     // why the generator waits (heat, the renderer's hold); empty: it may run
};
ReliefMaps CurrentReliefMaps();

// ---- World passes ----
// The consumer entity (SUNGLOW) asks which parts are on and then either leaves its own drawing to the fx pass or
// keeps it. Changes only at the Present that switches settings (EffectsReport::pending); everything false in «Низкая».
struct EffectsWorld
{
    bool lens_flare = false; // the post chain draws the sun glare: SUNGLOW leaves its glow, overflow and flare
                             // sprites of the sun out and reports the sun's visibility (SetEffectsSunGlare)
    // Shots and explosions light their surroundings through EffectsFlash; ShipLights then leaves its own D3D cannon
    // light out (the original's, lighting only the ships, which «Низкая» keeps).
    bool flash_lights = false;
};
EffectsWorld CurrentEffectsWorld();

// The sea's wave field as the settings to draw ask (fx::Settings::sea_cascades, sea_cascade_size): SEA follows a
// change at its next frame.
struct EffectsSea
{
    int cascades = 2;
    int size = 64;
    fx::SeaReflections reflections = fx::SeaReflections::Cube;
    bool scene_behind = false; // the look mixes the scene behind the water: EffectsSeaFrame::lid is wanted
};
EffectsSea CurrentEffectsSea();
// The sea's mirror of the whole scene (fx::SeaReflections::Full; renderer_bgfx README, "Scene mirror"), asked for by
// the sea every frame it is drawn: `level` the still water (absolute world), `widen` radians added to each half angle
// of the view. The renderer copies the scene's draws near the water into it, in this frame and the next. This frame's
// mirror; none when the device cannot make it (logged once).
std::optional<EffectsSeaMirror> SceneMirror(float level, float widen);

// `view` of the world passes is the world -> view matrix as the engine sees it (VRenderer::GetTransform(D3DTS_VIEW)):
// the device itself holds a camera-relative view, because Renderer moves the camera translation into the world matrix.
using EffectsMatrix = std::array<float, 16>;

} // namespace storm::render
