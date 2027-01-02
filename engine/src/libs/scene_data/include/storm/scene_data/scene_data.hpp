// Parsers of the scene data a game may keep in JSON files beside its models and places (no rendering):
//  * a model's materials per object      <model>.json beside <model>.gm     {"models": {...}}
//  * a hull's paint, its loose parts      manifest.json beside its textures  {"decor": {<model>: ...}}
//  * lighting presets, one per place      Lighting/*.json                    {"hours": {"0".."23": ...}}
//  * the camera's tone mapping and grade  INI/aces.json                      {type, exposure_ev, contrast, ...}
//  * the periods of the day               INI/time_of_day.json               {transition_hours, presets, celestial}
//  * horizon haze, height fog, clouds     INI/atmosphere.json                {horizon_haze, height_fog,
//  textured_clouds}
//  * when a model's LOD objects draw      INI/mesh_lod_profiles.json         {profiles: {<name>: ...}}
//  * the sea (or the engine's default)  INI/FFTSettings.json               {simulation, fft_wind_speed, ...}
//  * the sun shadows' penumbra            INI/shadows.json                   {angular_diameter, blocker_distance, ...}
//  * texture sets (grass, sails, blood)   texture_library.json               {grass_preset, sail_preset, ...}
//  * a place's surf                       <folder>_surf.json                 {version, profile, strokes}
//  * a place's painted ground             terrain-paint.json              {Version, HeightStrength, Slots, Surfaces}
//  * the roads on that ground             spline-roads.json               {Version, Nodes, Paths}
//  * an interior's lighting volumes        <folder>_interior_lighting.json    {version, volumes}
//  * an interior's baked light (binary)   <folder>_interior_lighting.irradiance  (ParseInteriorIrradiance)
// Every parser returns its result with a Report: `errors` are malformed JSON or values of the wrong type (the entry
// is skipped), `unknown_keys` the keys it does not model (JSON-path style), so nothing in a file is dropped unsaid.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace storm::scene_data
{

struct Report
{
    std::vector<std::string> errors;
    std::vector<std::string> unknown_keys;
    bool ok() const
    {
        return errors.empty();
    }
};

using Rgb = std::array<float, 3>;

// ---- model sidecar ----------------------------------------------------------------------------

struct LayerTextures
{
    std::string albedo, normal, rma;
    float tiling = 1.0f;

    bool operator==(const LayerTextures &) const = default;
};

// A lamp's glow ("fonar"): a soft corona round the object's centre on screen and lens flares (Caribbean Legend; its
// engine's defaults).
struct Fonar
{
    float halo_size = 0.25f; // world units
    float halo_intensity = 0.6f;
    Rgb halo_color{1.0f, 0.35f, 0.08f};
    float flare_intensity = 0.035f; // 0: no flares
    float flare_size = 0.035f;      // fraction of the screen's height
    float max_distance = 80.0f;     // seen up to
    float flare_distance = 25.0f;
    std::array<float, 3> offset{}; // from the object's centre

    bool operator==(const Fonar &) const = default;
};

// How an object's foot takes the ground's material where it meets it (Caribbean Legend's terrain blending): within
// `height` metres of the ground (varied by `noise`), at most `strength`, down to `depth` metres under it; the ground's
// albedo keeps the object's own luminance by `preserve_luminance`. The defaults and floors are the game's.
struct TerrainBlending
{
    float height = 0.45f, strength = 0.8f, noise = 0.25f, depth = 0.15f, preserve_luminance = 1.0f;

    bool operator==(const TerrainBlending &) const = default;
};

struct ModelMaterial
{
    bool reflection = false;
    bool alpha = false;
    bool alpha_ccw = false;          // alpha blended, the faces culled the other way round (the back ones drawn)
    bool point_shadow = true;        // casts the point lights' shadows (a lamp's own fixture says false)
    bool point_light = false;        // "PointLight"
    bool seabed = false;             // the place's sea floor under its water (the colour of the water over it)
    bool shore_wetness = false;      // wetted by the sea where it reaches
    bool characters_wetness = false; // a character's: wet up to where it waded
    bool floor = false; // "collision_class": "terrain": its collision is walked on (a porch's steps), it blocks no one
    std::string rma_texture, normal_texture,
        emission_texture; // as written, e.g. "Resource\\Textures\\Props\\Box_RMA.dds"
    // "material_packing": "aa_nrm": no rma map; the normal map holds the normal's x, y in R, G, the roughness in B and
    // the metal in A, the colour texture's alpha the occlusion (the material is opaque).
    bool packed_normal = false;
    std::string albedo_texture; // in place of the model's own colour texture (an atlas, with uv_region)
    // "uv_region": {"from": [u0, v0, u1, v1], "to": [...]}: the colour texture's coordinates map the rectangle `from`
    // onto `to`, as uv * xy + zw; the normal and rma maps keep the model's coordinates.
    std::optional<std::array<float, 4>> albedo_uv;
    std::string path_preset; // texture search preset: NONE, Props, Location, Vegetation, WorldMap, ShipOther
    std::string animation;   // vertex animation preset: plant, tent, river
    std::optional<float> emission, metallic, roughness;
    // Terrain-style layered material: three PBR layers blended over the base by an RGB mask.
    bool layer_material = false;
    float base_tiling = 1.0f;
    float normal_strength = 1.0f;
    std::string mask_texture;
    std::array<LayerTextures, 3> layers; // r, g, b
    // A puddle: water gathers where its mask passes the rain's threshold; the water's normal map.
    bool puddle_material = false;
    std::string puddle_mask_texture, puddle_normal_texture;
    std::optional<Fonar> fonar;
    std::string light_group; // the light type (a lights.ini section) a lamp's glow follows: its prefab's; empty: none
    std::optional<TerrainBlending> terrain_blending; // "terrain_blending": true, with its terrain_blending_* keys
    // "terrain_blending_source" as written; absent: decided by where the model lives (TerrainSource).
    std::optional<bool> terrain_source;
    bool separate_lod_material = false; // a level of detail drawn with its own entry, not its base object's
    // The world map's sea ("wdm_material", Caribbean Legend): the map draws the object with its own program from these
    // maps (the mask on the second texture coordinates: R depth, G surf, B wave activity), not as a material.
    bool wdm_material = false;
    std::string ocean_mask, large_normal_map, medium_normal_map, small_normal_map, foam_noise_map, cloud_texture,
        cloud_noise_texture;

    bool operator==(const ModelMaterial &) const = default;
};

// Whether a material is ground the blending objects take their material from: as its terrain_blending_source says,
// else when its model is a location's geometry (Caribbean Legend: the model's path holds "/locations/"). An object
// that blends into the ground is never ground itself.
inline bool TerrainSource(const ModelMaterial &material, bool location_geometry)
{
    return !material.terrain_blending && material.terrain_source.value_or(location_geometry);
}

// Whether a model's locators of this group are lights (Caribbean Legend lights a prop's locators by these groups).
bool IsLightGroup(std::string_view group);

// An object's look in one of a prefab's "texture_presets" (the variant a placement names): the maps it puts in place of
// its material's; an absent one keeps the material's.
struct PresetMaterial
{
    std::optional<std::string> albedo_texture, rma_texture, normal_texture;
    std::optional<std::array<float, 4>> albedo_uv; // its "uv_region", as ModelMaterial::albedo_uv
    // In place of the model's second texture (the occlusion on the second uv set); null: drawn without one.
    std::optional<std::optional<std::string>> ao_texture;

    bool operator==(const PresetMaterial &) const = default;
};

// A text the game writes on a model while it is played (a ship's name on its board, a shop's sign): how it is drawn at
// the locator of its name in the group "text", in a rectangle facing the locator's +z. The defaults are the game's.
struct TextLocator
{
    enum class Align : uint8_t
    {
        Left,
        Center,
        Right,
    };
    enum class Relief : uint8_t
    {
        Flat,
        Raised,
        Engraved,
    };
    std::string source; // the attribute whose value it shows until a script writes another text; empty: none
    std::string font = "FONT_DEFAULT";
    float scale = 1.0f; // of the font, without `fit`
    bool fit = true;    // enlarged or shrunk to the rectangle
    // With `fit`: a line that would be lower than this share of the rectangle is broken in two.
    float wrap_min_line_height = 0.0f;
    int texture_width = 1024, texture_height = 256;
    Align align = Align::Center;
    uint32_t color = 0xFFFFFFFF; // ARGB
    Relief relief = Relief::Flat;
    float relief_depth = 2.0f, relief_bevel = 2.0f;                            // texels
    float width = 2.0f, height = 0.5f, offset = 0.002f, max_distance = 150.0f; // metres
    float roughness = 1.0f, metallic = 0.0f;
    bool parallax = false; // "pom", which nothing draws
};

struct ModelSidecar
{
    std::map<std::string, TextLocator> text_locators; // keyed by the locator's name
    // The colour texture of a loose part that takes a hull's paint (HullDecor::color); empty: it takes none.
    std::string decor_paint_atlas;
    std::map<std::string, ModelMaterial> models; // keyed by the .gm object name
    // By preset id, then by .gm object name.
    std::map<std::string, std::map<std::string, PresetMaterial>> texture_presets;
    std::string lod_profile; // "lod": {"profile": <name>}; empty: none named
};

ModelSidecar ParseModelSidecar(std::string_view json, Report &report);

// What a hull's paint makes of a loose part of the ship (a board on the stern), from the manifest of the paint.
struct HullDecor
{
    std::optional<std::array<uint8_t, 3>> color; // r, g, b
    std::map<std::string, uint32_t> text_colors; // ARGB, by TextLocator's name
};
// Keyed by the part's model ("ship_plate_04").
std::map<std::string, HullDecor> ParseHullDecor(std::string_view json, Report &report);

// A skin of a character's clothes or of an item it wears (scheme.json in the skin's folder).
struct SkinScheme
{
    std::map<std::string, std::string> names; // by the language, "english"
    // By the model it fits: files of the skin's folder, by the texture of the model each stands for.
    std::map<std::string, std::map<std::string, std::string>> models;
};
std::optional<SkinScheme> ParseSkinScheme(std::string_view json, Report &report);
// "costume_items" of a character's outfits.json: the items worn over its clothes that have skins of their own.
std::vector<std::string> ParseCostumeItems(std::string_view json, Report &report);

// A texture path of a material file ("Resource\\Textures\\Props\\Box_RMA.dds", or "Props\\Box_RMA.dds" written relative
// to resource\textures) as the renderer names textures ("Props\\Box_RMA.dds"); nullopt for another resource folder.
std::optional<std::string> MaterialTextureName(std::string_view path);
// The material of a level of detail <base>_lod<N> (Caribbean Legend's rule): its own entry where that entry sets
// separate_lod_material, else its base object's without the lamp (fonar, PointLight; point_shadow as an object
// that names none); nullopt: the default material (no entry of its own that says so, and none for the base).
std::optional<ModelMaterial> LodMaterial(const ModelMaterial *base, const ModelMaterial *own);
// Whether a vertex whose second texture coordinate starts with `code` is of a strip of running water: a river, a fall
// or a pond that carries its flow (renderer_bgfx README, "Rivers"). A game also names "animation": "river" on textured
// falls and fountains, whose vertices hold plain coordinates.
bool RunningWaterStrip(float code);
// The flow of a plain strip of running water, one whose vertices carry none: across it u, along it v, `course` the v
// and the height of each vertex. It runs the way the strip descends, along v where it is level; negative: against v.
float PlainStripFlow(std::span<const std::array<float, 2>> course);
// The keys of a material that the renderer's material programs do not draw (renderer_bgfx README, "Materials").
// strip: its object is a strip of running water.
std::vector<std::string> UndrawnMaterialKeys(const ModelMaterial &material, bool strip);

// ---- mesh LOD profiles ------------------------------------------------------------------------

// The objects <name>_lod1.._lodN of a model stand in for <name> as it gets smaller on screen.
struct MeshLodProfile
{
    // Level i + 1 takes over below screen_size[i]: the object's bounding sphere's diameter over the screen's height.
    std::vector<float> screen_size;
    float hysteresis = 0.0f;    // a level changes only this fraction past its threshold
    float transition_ms = 0.0f; // the cross-fade between two levels
};

struct MeshLodProfiles
{
    int schema_version = 0;
    std::map<std::string, MeshLodProfile> profiles;
};

MeshLodProfiles ParseMeshLodProfiles(std::string_view json, Report &report);

// ---- grass cover --------------------------------------------------------------------------------

// Resource/INI/grass.json: past `start` metres from the camera, over `transition` more, the blades thin to
// `far_density` of their number and take `tint` by `strength` (Caribbean Legend's grass cover).
struct GrassCover
{
    bool enabled = false;
    float start = 0.0f, transition = 0.0f;
    float far_density = 1.0f;
    float strength = 0.0f;
    Rgb tint{};
};

GrassCover ParseGrassCover(std::string_view json, Report &report);

// ---- sun shadows --------------------------------------------------------------------------------

// Resource/INI/shadows.json: the sun's penumbra, as wide as its disc (`angular_diameter`, degrees) makes it over the
// distance from the caster (at most `blocker_distance` metres counted), and never wider than `penumbra_limit` metres.
// The defaults and the accepted ranges are the game's.
struct SunShadows
{
    float angular_diameter = 1.0f;
    float blocker_distance = 50.0f;
    float penumbra_limit = 0.75f;
    // The widest penumbra the file asks for (its radius, metres).
    float WidestPenumbra() const;
};

SunShadows ParseSunShadows(std::string_view json, Report &report);

// ---- texture library --------------------------------------------------------------------------

// The kinds of Resource/texture_library.json whose presets are texture sets; its other sections (cloud_preset,
// footprint_surfaces) have layouts of their own and are not read here.
enum class TextureKind : uint8_t
{
    Grass,
    Footprint,
    Blood,
    Blot,
    Sail,
    Rope,
    Flag,
    Count,
};
std::string_view TextureKindKey(TextureKind kind); // "grass_preset", ...

// One preset's maps as the file names them (game paths, MaterialTextureName; empty: none).
struct TexturePreset
{
    std::string albedo, rma, normal;
};
// Per kind, its presets by name ("default", ...).
struct TextureLibrary
{
    std::array<std::map<std::string, TexturePreset>, static_cast<size_t>(TextureKind::Count)> kinds;
    const std::map<std::string, TexturePreset> &operator[](TextureKind kind) const
    {
        return kinds[static_cast<size_t>(kind)];
    }
};
TextureLibrary ParseTextureLibrary(std::string_view json, Report &report);
// The preset of `kind` that sails, ropes and blood take: its `default`, the only one Caribbean Legend 2.0 has; null:
// none.
const TexturePreset *DefaultPreset(const TextureLibrary &library, TextureKind kind);

// ---- lighting preset --------------------------------------------------------------------------

struct PointLightGroup
{
    Rgb color{};
    float intensity = 0.0f;
};

struct Fog
{
    Rgb color{};
    float density = 0.0f;
};

struct SeaLighting
{
    Rgb color{};
    std::array<float, 3> params{};
    Rgb sky_color{};
    std::optional<Rgb> deep_color, shallow_color;
};

struct LightingHour
{
    // Colours are linear 0..1; an intensity scales its colour.
    Rgb ambient_color{};
    float ambient_intensity = 0.0f;
    Rgb sun_color{};
    float sun_intensity = 0.0f;
    float bloom_intensity = 0.0f, bloom_threshold = 0.0f, bloom_soft_threshold = 0.0f;
    float emission = 0.0f;
    float exposure = 1.0f;
    float shadow_ao = 1.0f;
    std::optional<Fog> fog;
    // How much of the sky the generated cloud layers cover in this hour, 0..1: the engine's own presets give it for a
    // game whose scripts give no weather rows of the day (Caribbean Legend's give the cover there, its files never).
    std::optional<float> cloud_cover;
    std::string hdr_texture;   // e.g. "resource/lighting/Day_Jungle.hdr"
    std::string night_texture; // the hour's other image-based light
    std::map<std::string, PointLightGroup> point_lights;
    std::optional<SeaLighting> sea;
};

struct GodRays
{
    bool enabled = false;
    float density = 0.0f, intensity = 0.0f, length = 0.0f;
    int quality = 0;
};

// An hour range [from, to) a point light group is lit in; from > to runs over midnight.
struct LitHours
{
    float from = 0.0f, to = 24.0f;
};

struct LightingPreset
{
    int schema_version = 0;
    std::string preset_name, description, grass_preset;
    std::string weather_type;       // "rain": an override of a few values of the place's preset
    std::string source_preset_name; // the preset an editor made this one from
    std::vector<std::string> location_ids;
    std::optional<GodRays> god_rays;
    std::array<std::optional<LightingHour>, 24> hours;
    // The sun's azimuth and noon height in degrees, as time_of_day.json gives them: Caribbean Legend lays its
    // sun by these instead of the time of day's under a preset of four hours (its world map's, one per season).
    std::optional<float> sun_azimuth, sun_height;
    // Whether the sky's light and its reflection fill the place (Caribbean Legend's rooms take theirs from their probes
    // and windows alone).
    bool ambient_light = true;
    // The hours each point light group (a light type: "torchlight", "candle") is lit in, by its lower-case name.
    std::map<std::string, std::vector<LitHours>, std::less<>> point_light_hours;
};

LightingPreset ParseLightingPreset(std::string_view json, Report &report);
// Whether the point light group `group` (any case) is lit at `hour` (0..24): a group `hours` does not list always is.
bool PointLightGroupLit(const std::map<std::string, std::vector<LitHours>, std::less<>> &hours, std::string_view group,
                        float hour);

// ---- tone mapping -----------------------------------------------------------------------------

struct ToneMapping
{
    std::string type; // "aces"
    int version = 0;
    float exposure_ev = 0.0f;
    float base_exposure = 1.0f; // > 0; a period's interior camera has its own
    float contrast = 1.0f;
    float saturation = 1.0f;
    float temperature = 0.0f, tint = 0.0f;
    Rgb color_filter{1.0f, 1.0f, 1.0f};
    Rgb lift{0.0f, 0.0f, 0.0f};
    Rgb gamma{1.0f, 1.0f, 1.0f};
    Rgb gain{1.0f, 1.0f, 1.0f};
};

ToneMapping ParseToneMapping(std::string_view json, Report &report);

// Whether the camera of a game's own engine grades and tones the luminance, by the source of its camera shader, which
// the game ships beside its data (the data keeps its keys and its version when that engine's formulas change). A
// camera with its contrast in ACEScc holds that encoding's range, 17.52 stops (S-2014-003).
bool CameraGradesLuminance(std::string_view shader_source);

// ---- time of day and atmosphere ---------------------------------------------------------------

// The four periods of a day, in the order every file's period table is kept here.
enum Period : int
{
    kDawn,
    kDay,
    kSunset,
    kNight,
    kPeriods
};
// Their names in the files.
inline constexpr std::array<std::string_view, kPeriods> kPeriodNames{"dawn", "day", "sunset", "night"};

// Hours 0..24, increasing: [0, 1] night -> dawn, [2, 3] dawn -> day, [4, 5] day -> sunset, [6, 7] sunset -> night.
using TransitionHours = std::array<float, 8>;

struct TimeOfDayPeriod
{
    Rgb light_color{};
    float light_intensity = 0.0f;
    float shadow_strength = 1.0f; // of the direct light's shadows: 0 none .. 1 full
    Rgb sky_day_radiance{}, sky_night_radiance{};
    Rgb sky_fill_color{};
    float sky_fill_intensity = 0.0f;
    Rgb diffuse_sky_tint{};
    Rgb ground_color{};
    float ground_intensity = 0.0f;
    float base_exposure = 1.0f; // > 0
    ToneMapping camera;
    ToneMapping interior_camera; // the camera of the interiors in this period
    float bloom_intensity = 0.0f, bloom_threshold = 1.0f, bloom_soft_threshold = 1.0f;
    float emission = 0.0f;
};

struct CelestialTimes
{
    float moon_overlap_hours = 0.0f, handoff_hours = 0.0f, twilight_hours = 0.0f;
    float shadow_morning_hour = 0.0f, shadow_evening_hour = 0.0f;
    float shadow_morning_fade_minutes = 0.0f, shadow_evening_fade_minutes = 0.0f;
};

struct TimeOfDay
{
    int version = 0;
    bool enabled = false;
    TransitionHours transition_hours{};
    std::string source_preset;
    // The sun's and moon's arc: its plane leans by the height and turns by the azimuth (degrees), for every place but
    // the world map; without the keys the game's engine takes 63 and 54.
    float sun_height = 63.0f, sun_azimuth = 54.0f;
    CelestialTimes celestial;
    std::array<TimeOfDayPeriod, kPeriods> periods{};
};

// Every key is required; transition hours that do not increase are an error.
TimeOfDay ParseTimeOfDay(std::string_view json, Report &report);

// ---- the engine's changes to a game's data -----------------------------------------------------

// A game's data file with the engine's `adjustment` of it: "game_file_sha256", the exact files it is made for, and
// "changes", the values it replaces, as a JSON merge patch. All of them are laid or none: nullopt without an error for
// a file it is not made for, with errors for a broken adjustment (a change that replaces no value of the file is one).
std::optional<std::string> AdjustGameData(std::string_view game_json, std::string_view adjustment, Report &report);

// Resource/INI/main_menu_lighting.json: the hour the main menu stands at and its sun's arc (TimeOfDay::sun_height,
// sun_azimuth). Every key is required.
struct MenuLighting
{
    float hour = 0.0f;
    float sun_height = 0.0f, sun_azimuth = 0.0f;
};
MenuLighting ParseMenuLighting(std::string_view json, Report &report);

struct HazeColor
{
    Rgb tint{}, radiance{};
    float brightness = 0.0f;
};

struct HorizonHaze
{
    bool enabled = false;
    bool sky_color = false; // the band takes the sky's colour near the horizon, tinted, instead of `radiance`
    float intensity = 0.0f;
    float sea_width_degrees = 0.0f, sky_width_degrees = 0.0f, edge_fade = 0.0f;
    float sea_start = 0.0f, sea_fade = 0.0f, sample_elevation_degrees = 0.0f;
    std::array<HazeColor, kPeriods> colors{};
    TransitionHours transition_hours{};
};

struct HeightFogPeriod
{
    float attenuation_distance = 0.0f; // metres; the density is its inverse
    float base_height = 0.0f, maximum_height = 0.0f;
    float start_distance = 0.0f, max_distance = 0.0f, max_opacity = 0.0f;
    float mip_near = 0.0f, mip_far = 0.0f, mip_max = 0.0f;
    Rgb color{}, tint{};
    bool sky_color = false;
};

struct HeightFogProfile
{
    bool enabled = false;
    std::array<HeightFogPeriod, kPeriods> periods{};
    TransitionHours transition_hours{};
};

// How the textured cloud layers look and are lit in one period (atmosphere.json textured_clouds.periods).
struct CloudPeriod
{
    float intensity = 0.0f;              // the clouds' radiance multiplier
    float opacity = 0.0f;                // how much of the base and upper layers shows, 0..1
    float edge_lighting_strength = 1.0f; // the thin edges' light multiplier
    float reflection_strength = 0.0f;
    float moon_intensity = 0.0f;
    float sun_transmission_strength = 0.0f, moon_transmission_strength = 0.0f;
    float sun_transmission_radius = 0.0f, moon_transmission_radius = 0.0f; // degrees
    float sun_intensity = 0.0f, ambient_intensity = 0.0f, sky_tint = 0.0f, lighting_contrast = 1.0f;
    float twilight_sun_multiplier = 0.0f, twilight_base_lighting = 0.0f, twilight_warmth = 0.0f;
    float twilight_edge_color = 0.0f, twilight_opposite_strength = 0.0f;
    float twilight_transition_width = 0.0f; // degrees
    float twilight_ambient_intensity = 0.0f;
    Rgb twilight_tint{};
};

// The periods blend by the time of day's transition hours.
struct TexturedClouds
{
    bool enabled = false;
    std::array<float, 3> rotation_speeds{}; // the upper, base and rain layers'; 0 holds a layer, below 0 reverses it
    std::array<CloudPeriod, kPeriods> periods{};
    // The baked cloud files (.bmsky, under Resource/Textures/WEATHER/Cloud) each layer may draw, as written: the
    // upper (cirrus), base (cumulus) and rain layers'. Empty: the layer has none.
    std::array<std::vector<std::string>, 3> layer_files;
};

// The haze of the scripts' fog where the fog takes the drawn sky's colour (atmosphere.json far_haze, a section of
// the engine's own data for a game lit by its places' hours): it begins start_distance metres from the eye and covers
// at most a period's max_opacity, so near land stays clear and far land keeps some of its relief.
struct FarHaze
{
    bool enabled = false;
    float start_distance = 0.0f;
    std::array<float, kPeriods> max_opacity{};
    TransitionHours transition_hours{};
};

// The shafts of the sun or the moon over the sky behind occluders (atmosphere.json light_shafts, a section of the
// engine's own data, used by every game whose data does not give one): per period the sun's and the moon's strength,
// how far toward the light the sky is smeared (a share of the way) and how fast the smear fades (falloff); the
// source's angular radius (radians) and the view depth over which the shafts fade in (metres).
struct LightShafts
{
    bool enabled = false;
    float sun_radius = 0.0f, moon_radius = 0.0f, near_fade = 0.0f;
    std::array<float, kPeriods> sun_intensity{}, moon_intensity{}, length{}, falloff{};
    TransitionHours transition_hours{};
};

// How the clear sky is graded where it is drawn, per period (environment::SkyLook).
struct SkyAppearancePeriod
{
    Rgb tint{1.0f, 1.0f, 1.0f}, zenith_color{1.0f, 1.0f, 1.0f}, horizon_color{1.0f, 1.0f, 1.0f};
    Rgb sunset_color{1.0f, 1.0f, 1.0f}, opposite_color{1.0f, 1.0f, 1.0f};
    float saturation = 1.0f, contrast = 1.0f, exposure_ev = 0.0f;
    float gradient_strength = 0.0f, gradient_height_deg = 0.0f, gradient_power = 0.0f;
    float sunset_strength = 0.0f, sunset_height_deg = 0.0f, sunset_width_deg = 0.0f, opposite_strength = 0.0f;
    float solar_glow_strength = 0.0f, solar_glow_radius_deg = 0.0f;
};

struct SkyAppearance
{
    bool enabled = false;
    std::array<SkyAppearancePeriod, kPeriods> periods{}; // blended by the time of day's transition hours
};

struct Atmosphere
{
    int version = 0;
    std::optional<TimeOfDay> time_of_day; // the light of the places this atmosphere is for, instead of the game's
    std::optional<SkyAppearance> sky_appearance;
    std::optional<HorizonHaze> horizon_haze;
    bool height_fog = false;                   // height_fog.enabled
    std::optional<HeightFogProfile> land, sea; // height_fog.profiles.Land / Sea
    std::optional<TexturedClouds> textured_clouds;
    std::optional<FarHaze> far_haze;
    std::optional<LightShafts> light_shafts;
};

Atmosphere ParseAtmosphere(std::string_view json, Report &report);

// ---- FFT sea -----------------------------------------------------------------------------------

// One wave cascade of INI/FFTSettings.json's "simulation": the patch it is made on (size, in the game's simulation
// units), how fast its clock runs, its height factor, how far its patch is stretched over the water and its
// horizontal displacement factor.
struct FftCascadeSettings
{
    float size = 0.0f;
    float speed = 0.0f;
    float intensity = 0.0f;
    float spatial_scale = 0.0f;
    float choppiness = 0.0f;
};

// The sea's whitecaps (fft_sea_foam_*, fft_foam_*): where the main cascade's surface is squeezed (its Jacobian below
// `threshold`, over `softness`) foam is made, `strength` x `source` of it, building up at `generation` and fading at
// `decay` per second; drawn above `cutoff` (over `draw_softness`) through a pattern of `pattern_world_size` metres,
// fading out between `fade_start` and `fade_end` metres from the camera.
struct FftWhitecapSettings
{
    float threshold = 0.0f, softness = 0.0f, strength = 0.0f, source = 0.0f;
    float generation = 0.0f, decay = 0.0f;
    float pattern_world_size = 0.0f, cutoff = 0.0f, draw_softness = 0.0f;
    float fade_start = 0.0f, fade_end = 0.0f;
};

// One period's look of the sea ("appearance": dawn, day, sunset, night), the keys the sea draws: the whitecaps' colour
// and opacity; the surf's foam colour and brightness; the water's deep and shallow colours and its brightness; the
// sky's reflection (how strong, how sharp, how far the waves bend it, its Fresnel curve between the facing and grazing
// weights, its brightness limit); the sun's and moon's glare (strength, sharpness of the highlight, peak limit).
struct FftSeaAppearance
{
    Rgb foam_color{};
    float foam_brightness = 0.0f;
    float foam_roughness = 0.0f;
    float sea_foam_opacity = 0.0f;
    Rgb deep_color{}, shallow_color{}; // of the light the water gives back: times `scattered_light`
    float scattered_light = 1.0f;      // half of water_turbid_gain (FftWaterSettings::clear)
    Rgb shore_foam_color{};
    float shore_foam_brightness = 0.0f;
    float water_brightness = 0.0f;
    float reflection_intensity = 0.0f, reflection_clarity = 0.0f, reflection_distortion = 0.0f;
    float reflection_sky_brightness = 0.0f, reflection_fresnel_power = 0.0f;
    float reflection_facing_strength = 0.0f, reflection_grazing_limit = 0.0f, reflection_brightness_limit = 0.0f;
    float reflection_object_strength = 0.0f; // the reflected objects' radiance over the sky's
    float sun_glare_intensity = 0.0f, sun_glare_sharpness = 0.0f, sun_glare_brightness_limit = 0.0f;
    float moon_glare_intensity = 0.0f, moon_glare_sharpness = 0.0f, moon_glare_brightness_limit = 0.0f;
    // The ships' foam (FftShipWake): the fresh foam on the wake's crests and the old foam of the hull's collar, each
    // colour times `ship_foam_brightness`, their roughness, and the opacity of both.
    Rgb ship_foam_fresh_color{}, ship_foam_old_color{};
    float ship_foam_brightness = 0.0f, ship_foam_fresh_roughness = 0.0f, ship_foam_old_roughness = 0.0f;
    float ship_foam_opacity = 0.0f;
};

// One arm of a ship's wake (fft_ship_wake.bow, .stern, .keel) at the slow or the fast end of its speed range: the
// ridge's height (metres), half width before `thickness`, length along the hull's way, angle off the keel (degrees),
// decay along its length, how far the bow's arm follows the hull's side, how much wider its tail grows, its offset
// along the hull and the share of the hull's length it starts along.
struct FftWakeShape
{
    float height = 0.0f, width = 0.0f, length = 0.0f, angle = 0.0f, decay = 0.0f;
    float hull_follow = 0.0f, tail_width = 0.0f, offset = 0.0f, hull_length = 0.0f;
};
// An arm: it rises from `minimum_speed` to its slow shape at `slow_speed` and turns into its fast shape at
// `fast_speed` (knots), offset along the hull, its width times `thickness`.
struct FftWakeArm
{
    bool enabled = false;
    float minimum_speed = 0.0f, slow_speed = 0.0f, fast_speed = 0.0f, offset = 0.0f, thickness = 0.0f;
    FftWakeShape slow, fast;
};
// The waves and foam a ship's hull makes on the sea (fft_ship_wake, fft_ship_wave_height, fft_ship_foam_*): the
// bow's V, the stern's and the keel's wash (`bow`, `stern`, `keel`); the bow's bend into the hull between two speeds
// (knots), its tip, reach along the hull and flare; the stern arms' separation; the keel wash's crest and trough;
// the smallest square (metres) the wake is drawn into. `wave_height` scales the waves (0: fft_ship_waves_enabled
// false); the foam on their crests is `foam_strength` (0: fft_ship_foam_enabled false) of each arm's strength, width
// and extra decay where a ridge's height times `wave_height` passes `crest_threshold`. The hull's contact foam:
// `contact_strength` within `foam_radius` metres of the hull, its pattern `object_foam_texture_scale` metres.
struct FftShipWake
{
    FftWakeArm bow, stern, keel;
    float bow_bend_start_speed = 0.0f, bow_bend_end_speed = 0.0f, bow_bend_power = 0.0f;
    float bow_tip_offset = 0.0f, bow_hull_reach = 0.0f, bow_flare_start = 0.0f, bow_flare_smoothing = 0.0f;
    float stern_separation = 0.0f;
    float keel_crest = 0.0f, keel_trough = 0.0f, keel_crest_length = 0.0f, keel_trough_length = 0.0f;
    float minimum_world_size = 0.0f;
    float wave_height = 0.0f;
    float foam_strength = 0.0f;
    float bow_foam_strength = 0.0f, bow_foam_width = 0.0f, bow_foam_decay = 0.0f;
    float stern_foam_strength = 0.0f, stern_foam_width = 0.0f, stern_foam_decay = 0.0f;
    float keel_foam_strength = 0.0f, contact_strength = 0.0f, foam_radius = 0.0f, crest_threshold = 0.0f;
    float object_foam_texture_scale = 0.0f;
};

// The ships' foam as patches laid on the water (the object fft_ship_foam): each hull within `far_distance` metres of
// the camera (the nearest `maximum_ships`, sharing `maximum_patches`) lays patches from three sources, its two bow
// sides (`bow_trail_position` of the half length behind the stem) and its stern (`stern_offset` metres behind the
// middle), one every so many metres it travels (`eddy_size` over `emission_rate`). A patch's width and density come
// from the hull's speed between `minimum_speed` and `full_speed` (knots), the bow's `bow_width`, `bow_strength`,
// the stern's `stern_width`, `stern_strength`, its core and edge strengths; it drifts back (`drift`), is carried
// along (`advection`) against a drag of `flow_drag`, spreads (`spread`, `bow_spread`), stretches (`stretch`, over
// `animation_duration` at `animation_speed`), fades by `decay` and dies at `lifetime` seconds (the stern's sooner,
// when its trail between `slow_length` and `fast_length` metres is left behind); drawn faded out from
// `near_distance` to `far_distance`, each patch's shape eaten away by `breakup`; `strength` thickens every patch (the
// power its clearness is raised to). They are drawn again at fine texels in a square of `detail_world_size` metres
// around the camera, which the sea reads up to `detail_near_distance` metres from the camera and fades out by
// `detail_far_distance`; there the bubbles under the patches tint the water by `subsurface`.
struct FftShipFoamPatches
{
    float strength = 0.0f, bow_strength = 0.0f, bow_width = 0.0f, bow_trail_position = 0.0f;
    float minimum_speed = 0.0f, full_speed = 0.0f, slow_length = 0.0f, fast_length = 0.0f, lifetime = 0.0f;
    float stern_strength = 0.0f, stern_width = 0.0f, stern_offset = 0.0f, spread = 0.0f, decay = 0.0f;
    float core_strength = 0.0f, edge_strength = 0.0f, eddy_size = 0.0f, breakup = 0.0f;
    float animation_speed = 0.0f, animation_duration = 0.0f, emission_rate = 0.0f, drift = 0.0f, advection = 0.0f;
    float flow_drag = 0.0f, bow_spread = 0.0f, stretch = 0.0f, subsurface = 0.0f, near_distance = 0.0f;
    float far_distance = 0.0f;
    float detail_world_size = 0.0f, detail_near_distance = 0.0f, detail_far_distance = 0.0f;
    int maximum_patches = 0, maximum_ships = 0;
};

// The water of a place's shallows (fft_lagoon): clear, each channel dying out over its own way through it.
struct FftShallowWater
{
    float limit = 0.0f;                                         // the depth it ends at (metres)
    float half_red = 0.0f, half_green = 0.0f, half_blue = 0.0f; // the way through water that halves each (metres)
    float bend = 0.0f;        // 0: the straight way to the floor, 1: the refracted one, above: clearer still at a slant
    float scatter = 0.0f;     // how strong the water's own light is there
    float tint_amount = 0.0f; // how much of the shallow colour `tint` replaces
    Rgb tint{};
    // The light on what lies under it: how strong the sun's and the sky's are there, the caustics' share, and how much
    // of the channels' loss the light takes on its way down.
    float sun = 0.0f, sky = 0.0f, caustics = 0.0f, down = 0.0f;
};

// The water's body (fft_deep_opacity .. fft_shore_fade): its opacity from `shallow_opacity` to `deep_opacity` over
// `depth_opacity` metres of water behind the surface (curve `power_opacity`), its colour from the period's shallow
// colour to its deep one where the sea floor lies `color_depth` metres down (over the last `color_depth_fade`), the
// light absorbed per metre and the shore's fade-in; and the far sea drawn flat (fft_horizon_sea_*: `horizon_strength`
// of it reached between `horizon_start` and `horizon_end` metres). A revision of the look colours a location's water by
// the place as well (fft_shallow_color_radius with fft_shallow_color_fade, both or neither): the shallow colour within
// `shallow_radius` metres of the location's origin, whatever its floor, blending over the last `shallow_fade` of them.
// That revision also lights the water's body by the sun and eases the reflection later (`shallow_zone`: the keys are
// there; src/libs/sea README.md "Water look").
// A later revision states the light inside the water apart from its colours (`clear`: every period has
// water_turbid_gain); the water then gives back exactly the share of light that does not come through from behind it.
// With it a place with a surf map may have shallows of their own clearness (`shallow`), and the waves' slopes bend what
// is seen through the water (`refraction`, pixels of a screen 1080 high at a slope of 1; fft_refraction_*, 0: not).
// `near_objects`: the mirror's near objects show at slanting looks more than the sky does (fft_reflection_planar with
// fft_reflection_enhanced).
struct FftWaterSettings
{
    bool clear = false;
    std::optional<FftShallowWater> shallow;
    float refraction = 0.0f;
    bool near_objects = false;
    float deep_opacity = 0.0f, shallow_opacity = 0.0f, depth_opacity = 0.0f, power_opacity = 0.0f;
    float absorption = 0.0f, shore_fade = 0.0f;
    float color_depth = 0.0f, color_depth_fade = 0.0f;
    float horizon_strength = 0.0f, horizon_start = 0.0f, horizon_end = 0.0f;
    bool shallow_zone = false;
    float shallow_radius = 0.0f, shallow_fade = 0.0f;
};

// The foam of a place's surf (fft_shore_foam_*; PlaceShoreFoam): lace born behind each
// breaking wave (its intensity, cutoff, softness, pattern size, lifetime, drift and distortion, a noise's scale), in
// a band of the surf's profile depth (near and far depth, their fades), the waves' crest front (intensity, width,
// edge fade, offset, pattern size, speed), the wave phase's offset, a slow variation of its strength (mask size,
// speed, minimum, maximum) and its relief's normal strength.
struct FftShoreFoam
{
    float intensity = 0.0f, cutoff = 0.0f, softness = 0.0f, noise_scale = 0.0f;
    float pattern_world_size = 0.0f, lifetime = 0.0f, drift = 0.0f, distortion = 0.0f;
    float near_depth = 0.0f, far_depth = 0.0f, near_fade = 0.0f, far_fade = 0.0f;
    float phase_offset = 0.0f, front_offset = 0.0f, front_edge_fade = 0.0f, normal_strength = 0.0f;
    float front_intensity = 0.0f, front_width = 0.0f, front_size = 0.0f, front_speed = 0.0f;
    float mask_size = 0.0f, mask_speed = 0.0f, mask_minimum = 0.0f, mask_maximum = 0.0f;
};
// Caustics on what lies under the water of a place (fft_caustics_*, with fft_caustics_enabled): their strength, the
// pattern's size in metres and its speed, the depth at which they are half as strong, the pattern's cutoff and
// softness, and the depth below the still level over which they grow from none at the waterline (the optional
// fft_caustics_shore_depth, above 0; 0.2 m without it).
struct FftCaustics
{
    float intensity = 0.0f, world_size = 0.0f, speed = 0.0f, depth_fade = 0.0f, cutoff = 0.0f, softness = 0.0f;
    float shore_depth = 0.2f;
};

// The macro cascade calmed near the sea's island (fft_island_waves_*): times `near_strength` within `inner_distance`
// metres of land, rising to 1 at `outer_distance` along a curve of `curve`.
struct FftIslandWaves
{
    float near_strength = 0.0f, inner_distance = 0.0f, outer_distance = 0.0f, curve = 0.0f;
};

// The sea wetting what it reaches (fft_shore_wetness_*: the places' shore materials; characters_wetness_*: the
// characters who wade): the wetness rises at `speed` (1/s) where the water is above the surface, dries over `drying`
// seconds (the shore's lowered roughness, its film, over `film_drying`), darkens the albedo by exp2(-2 darkening wet)
// and lowers the roughness towards `roughness`; `edge` (metres) softens the water's line.
// The whitecaps of a storm (script_storm_whitecaps): as the script waves' significant height grows from
// `from_height` to `to_height` metres, the whitecaps' threshold and strength rise to these.
struct FftScriptStormWhitecaps
{
    float from_height = 0.0f, to_height = 0.0f, threshold = 0.0f, strength = 0.0f;
};

struct FftShoreWetness
{
    float speed = 0.0f, drying = 0.0f, film_drying = 0.0f, darkening = 0.0f, roughness = 0.0f, edge = 0.0f;
};
struct FftCharactersWetness
{
    float speed = 0.0f, drying = 0.0f, darkening = 0.0f, roughness = 0.0f, edge = 0.0f;
};
// The water running up a beach and back (swash), simulated over the ground of the shore-wetted objects within
// `draw_distance` metres of the camera: its foam sheet on the water (water_foam_*: amount, pattern scale in metres,
// relief) with a rim `contact_width` at the waterline, `opacity` and `lifetime` seconds of its foam; on the ground
// (with `ground`) foam parcels launched where the water rises over it (parcel_*: size in cells, push up and return,
// lifetime share of a wave period, density, opacity, normal smoothing, roughness).
struct FftShoreSwash
{
    bool ground = false;
    float opacity = 0.0f, lifetime = 0.0f, draw_distance = 0.0f;
    float parcel_size = 0.0f, parcel_push = 0.0f, parcel_return = 0.0f, parcel_lifetime = 0.0f, parcel_density = 0.0f,
          parcel_opacity = 0.0f, parcel_normal_smoothing = 0.0f, parcel_roughness = 0.0f;
    float water_foam_amount = 0.0f, water_foam_scale = 0.0f, water_foam_normal = 0.0f, contact_width = 0.0f;
};

// INI/FFTSettings.json: the keys the sea models; every other key is reported as unknown.
struct FftSeaSettings
{
    // the waves over a place's surf band (a surf map, SurfMap) reach their full height at this depth of the band's
    // profile (fft_shore_fft_full_depth, metres); 0 without the key
    float shore_full_depth = 0.0f;
    std::optional<FftIslandWaves> island_waves;   // all of its keys with fft_island_waves_enabled true, or none
    std::optional<FftShoreFoam> shore_foam;       // all of its keys, or none
    std::optional<FftCaustics> caustics;          // all of its keys with fft_caustics_enabled true, or none
    std::optional<FftShoreWetness> shore_wetness; // all of its keys with its enabled key true, or none
    std::optional<FftCharactersWetness> characters_wetness; // the same
    std::optional<FftShoreSwash> shore_swash;               // all of its keys, with shore_wetness, or none
    FftCascadeSettings macro, main, micro;
    float main_warp_strength = 0.0f;              // metres the main cascade's sampling is pushed around
    float main_warp_world_size = 0.0f;            // metres of one cell of that push's noise
    float wind_speed = 0.0f;                      // m/s of the wind the spectrum is made for (fft_wind_speed)
    std::optional<FftWhitecapSettings> whitecaps; // all of its keys, or none (fft_sea_foam_enabled false: none)
    // all of its keys (and the ship foam's in every period) with its waves or its foam enabled, or none
    std::optional<FftShipWake> ship_wake;
    // the ships' foam as patches laid on the water behind them (the object fft_ship_foam, enabled, with all of the keys
    // FftShipFoamPatches reads), or none; with it ship_wake has no crest or contact foam
    std::optional<FftShipFoamPatches> ship_foam_patches;
    std::array<FftSeaAppearance, kPeriods> appearance{}; // by TimeOfDayPeriod index
    // the water's look (all of its keys at the top level and in every period)
    FftWaterSettings water;
    // The sea's height follows the weather's Sea2 wave heights (Sea.Sea2.Amp1, Amp2 under Sea.MaxSeaHeight) and its
    // still level stands raised as those waves' was, for a game whose scripts tune ships and places to them; false:
    // the waves stand as the weather's wind lets them, about the still level.
    bool script_wave_heights = false;
    // With script_wave_heights and whitecaps: a storm's whitecaps, all of its keys, or none.
    std::optional<FftScriptStormWhitecaps> script_storm_whitecaps;
    // The water's body is lit by the weather's sky light (its fill against a clear day's), for a game whose weather
    // darkens the sky without its exposure; false: the look's colours stand as they are.
    bool water_follows_light = false;
};
FftSeaSettings ParseFftSeaSettings(std::string_view json, Report &report);
// The look of an hour: the periods' appearance weighted by the hour's share of each (by TimeOfDayPeriod index).
FftSeaAppearance BlendFftAppearance(const std::array<FftSeaAppearance, kPeriods> &appearance,
                                    const std::array<float, kPeriods> &shares);

// ---- surf map ----------------------------------------------------------------------------------

// A place's surf (<folder>_surf.json in the folder of a location's or a sea island's models): shorelines painted as
// strokes, each point x, z and the width of the surf band seaward of it (metres), optionally the band's direction
// there (a unit vector; version 2 and later). The profile shapes the breaking waves that run up the band.
struct SurfProfile
{
    float height = 0.0f, spacing = 0.0f, speed = 0.0f, steepness = 0.0f, variation = 0.0f;
    // the share of the sea settings' shore foam this surf has; the maps made for shore foam without lace (the settings'
    // intensity 0, Caribbean Legend's later builds) leave it out: the settings' own
    float foam = 1.0f;
    float sea_blend_percent = 22.0f; // how much of the band's seaward part fades back into the open sea
    float draw_distance = 600.0f;
    std::map<std::string, float> shore_foam; // "shoreFoam": fft_shore_foam_* by key
};
// The foam of the surf of a place with this profile, none where the settings have none. Settings without a swash: a
// surf map's shoreFoam values in place of the settings' own, both intensities times the map's `foam`. Settings with a
// swash (shore_swash) give their shore's foam to it: their own values hold alone, and what the maps still carry from
// before it is not read. The shoreFoam names that are no key of it are added to `unknown`.
std::optional<FftShoreFoam> PlaceShoreFoam(const FftSeaSettings &settings, const SurfProfile &profile,
                                           std::vector<std::string> &unknown);
struct SurfPoint
{
    float x = 0.0f, z = 0.0f, width = 0.0f;
    std::optional<std::array<float, 2>> direction;
};
struct SurfStroke
{
    bool closed = false, flip = false, suppress_waves = false, from_island_mask = false;
    float strength = 0.0f;
    float suppression_distance = 100.0f; // metres of calm water behind the line when suppress_waves
    std::vector<SurfPoint> points;
};
struct SurfMap
{
    std::string preset;
    SurfProfile profile;
    std::vector<SurfStroke> strokes;
};
// Errors as the game's engine refuses a map: versions 1..3, a stroke's points 2 (3 closed) .. 4096, a point of 3
// numbers (or 5 from version 2), a width under 1 m (1 mm for a stroke traced from the island's mask), a direction not
// of unit length, two consecutive points closer than 1 mm, a closed stroke repeating its first point.
SurfMap ParseSurfMap(std::string_view json, Report &report);

// ---- interior lighting -------------------------------------------------------------------------

// How a lighting volume lights its inside in one period of the day. Defaults are Caribbean Legend's for a volume whose
// file leaves the key out: its new volume's values, except tint_mix and exterior_ev, which its reader takes as 0 when
// absent.
struct InteriorPeriodLighting
{
    float diffuse = 0.25f; // the ambient inside: its luminance times the tint (tint_mix) and itself (the rest)
    Rgb tint{1.0f, 0.84f, 0.68f};
    float tint_mix = 0.0f;
    float exposure_ev = 0.75f; // added to the camera's exposure (EV) while the camera is inside, by its fade there
    float exterior_ev = 0.0f;  // the outside seen from inside brightened by this many EV
    float gi_strength = 1.0f, gi_smoothing = 0.0f, gi_saturation = 1.0f, gi_directionality = 1.0f;
    Rgb window_tint{1.0f, 1.0f, 1.0f}; // "window_bake_tint": times the sky's colour in the windows' light
    // What the bake took (already in the grids).
    float gi_spacing = 2.0f, gi_celestial = 1.0f, gi_windows = 1.0f, gi_points = 1.0f;
    float gi_dark_fill_threshold = 0.0f, gi_dark_fill_strength = 0.0f;
    int gi_rays = 128;
};
// A lighting volume of an interior (<folder>_interior_lighting.json beside its models): an oriented box (rotation in
// degrees about x, y, z as Caribbean Legend turns its boxes) in which the ambient is tinted and the baked light of the
// matching irradiance grid is added. Its settings stand in the volume itself, the same for the whole day, or per
// period in "gi_by_period", where a period follows the day in every key it leaves out.
struct InteriorLightingVolume
{
    std::string id, name;
    bool enabled = true;
    bool static_lighting = false; // only the day is baked, and lights every period
    std::array<float, 3> position{}, rotation{}, size{8.0f, 5.0f, 8.0f};
    float blend_distance = 0.5f; // metres over which the volume fades in from its faces
    std::array<InteriorPeriodLighting, kPeriods> periods{};
};
// The daylight through the place's windows (its locators of the group good_rays): by day and by night an intensity
// and the metres it reaches from a window. Defaults are that engine's; a file without the block has none.
struct InteriorWindowLighting
{
    bool enabled = false;
    float day_intensity = 5.0f, day_reach = 5.0f, night_intensity = 0.94f, night_reach = 6.27f;
};
struct InteriorLighting
{
    int version = 0;
    std::vector<InteriorLightingVolume> volumes;
    InteriorWindowLighting windows;
    std::vector<int> reversed_windows; // the numbers of the windows whose corners run the other way round
};
InteriorLighting ParseInteriorLighting(std::string_view json, Report &report);

// The baked light of an interior (<folder>_interior_lighting.irradiance, magic HSEGI001 or HSEGI002): per volume and
// period of the day (TimeOfDayPeriod order) a grid of probes over the volume's box, each the irradiance as spherical
// harmonics up to the first band (e(n) = dc + n.x * l1[0] + n.y * l1[1] + n.z * l1[2], linear RGB) and the distance to
// the nearest surface in 16 octahedral bins. A probe inside a wall is not valid.
struct IrradianceProbe
{
    Rgb dc{};
    bool valid = false;
    std::array<Rgb, 3> l1{};
    std::array<float, 16> depth{};
};
struct IrradianceGrid
{
    std::string volume; // the id of its InteriorLightingVolume
    int period = 0;
    std::array<int, 3> dims{};
    std::array<float, 3> position{}, rotation{}, size{};
    uint64_t key = 0; // the baking engine's hash of the volume's settings (not checked: it guards that editor's cache)
    std::vector<IrradianceProbe> probes; // x fastest, then y, then z
    // HSEGI002: how much of each window of the place a probe sees, 0 none .. 255 all: `windows` bytes a probe, the
    // windows in the order of their numbers. Baked in one period's grid of a volume (the geometry is every period's);
    // 0 windows: this grid has none.
    int windows = 0;
    uint64_t window_key = 0; // the baking engine's hash of the windows (not checked, as `key`)
    std::vector<uint8_t> window_sight;
};
struct InteriorIrradiance
{
    std::vector<IrradianceGrid> grids;
};
// Errors as the game's engine refuses a file: the magic, at most 128 grids, a volume id of 1..64 bytes, a period over
// 3, a box that is not finite with a positive size, 1..8192 probes, a value that is not finite, a short or a long file;
// and more than 64 windows, or a window word that is not three bytes.
InteriorIrradiance ParseInteriorIrradiance(std::string_view bytes, Report &report);

// ---- painted ground ----------------------------------------------------------------------------

// Ground painted in 16 slots over a model's own mesh (Caribbean Legend 2.0.3): each vertex mixes up to four of them.
// Its world, in the projections and in the roads' nodes, has the models' x mirrored.
struct PaintSlot
{
    enum class Projection : uint8_t
    {
        ModelUv,   // the model's first texture coordinates
        WorldXz,   // the world's x, z
        Triplanar, // the three world planes, shared by the normal
    };
    std::string albedo; // colour, the height in its alpha; empty: an unused slot
    std::string normal; // the normal's x, y; the roughness and the occlusion in blue and alpha
    Projection projection = Projection::ModelUv;
    float scale = 1.0f; // times the coordinates: repeats per unit of uv, or per metre
};
inline constexpr size_t kPaintSlots = 16;

// The vertices of a surface up to `end` (from the palette before) hold the weights of these slots in the bytes of
// their colour, in this order.
struct PaintPalette
{
    uint32_t end = 0;
    uint8_t count = 0;
    std::array<uint8_t, 4> slots{};
};
struct PaintSurface
{
    std::string signature;   // upper-case SHA-256 of the mesh the painting was made on
    std::string weight_hash; // and of its weights by slot
    std::vector<PaintPalette> palettes;
};
struct TerrainPaint
{
    float height_strength = 0.0f; // 0..1: how far a slot's height decides against its weight
    std::array<PaintSlot, kPaintSlots> slots;
    std::map<std::string, PaintSurface> surfaces; // by "<model>.gm/<object index>/<object name>", lower case
};
// nullopt where the file as a whole cannot be used; a malformed surface is an error and left out.
std::optional<TerrainPaint> ParseTerrainPaint(std::string_view json, Report &report);

// A road along a curve through its nodes, laid into the painted ground.
struct RoadPath
{
    std::string id;
    std::vector<std::array<float, 3>> nodes;
    float width = 0.0f;                    // metres
    float tile_length = 0.0f;              // metres along the road per repeat of its textures
    float edge_width = 0.0f;               // metres from its edge over which it fades in
    std::string albedo, normal, edge_mask; // as PaintSlot's; the mask (R) may be absent
};
// The roads in their order (an earlier one lies on top). A malformed path is an error and left out.
std::vector<RoadPath> ParseSplineRoads(std::string_view json, Report &report);

// A point of a place where one of its items may lie for the player to take.
struct WorldPickup
{
    std::string id;
    std::vector<std::string> items;
    std::array<float, 3> position{};
    std::array<float, 3> rotation{}; // Euler angles, degrees
    std::array<float, 3> scale{1.0f, 1.0f, 1.0f};
    int respawn_hours = 0; // 0: taken once
};
// A malformed point is an error and left out.
std::vector<WorldPickup> ParseWorldPickups(std::string_view json, Report &report);

} // namespace storm::scene_data
