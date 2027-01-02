// CPU side of the drawn sky (fs_fx_sky.sc): the atmosphere and its haze band at the horizon, from which the fog
// colour of the scene and the scene grade are taken.
#pragma once

#include "storm/fx/cloud_cubes.hpp"

#include <storm_glm.h>

#include <array>
#include <cstdint>
#include <vector>

namespace storm::fx
{

// The scene environment's sky (storm/environment/state.hpp), linear, in the scene's light units. Every field but the
// layers' turn and the drawn sky's grade is an input of ComputeSky: SkyStill compares it.
struct WeatherInput
{
    glm::vec3 sun_dir{0.0f, 1.0f, 0.0f}; // towards the sun, y up, also below the horizon
    glm::vec3 moon_dir{0.0f, -1.0f, 0.0f};
    float daylight = 1.0f; // 1 the sky lit by the sun .. 0 by the moon (stars)
    float exposure = 1.0f; // scene -> display
    glm::vec3 sky_day{2.0f};
    glm::vec3 sky_night{0.01f, 0.02f, 0.025f};
    // The discs: each body's own light and its sprite's half size (the tangent of the angle to its edge; 0: none).
    glm::vec3 sun_light{0.0f}, moon_light{0.0f};
    float sun_size = 0.0f, moon_size = 0.0f;
    // The haze band: opacity at the horizon, the sine of its height, its edge's fade, the tangent of the elevation its
    // colour is taken at; with haze_from_sky haze_color tints the atmosphere's there.
    float haze = 0.0f, haze_height = 0.15f, haze_edge = 1.0f, haze_sample = 0.0f;
    glm::vec3 haze_color{0.0f};
    bool haze_from_sky = false;
    bool fog_from_horizon = false; // environment::State::fog_from_horizon
    // Height fog (environment::State's fog fields); fog_end: how far the sky stands in it (0: the fog leaves the sky).
    glm::vec3 fog_color{0.0f};
    float fog_density = 0.0f, fog_base = 0.0f, fog_layer = 0.0f, fog_start = 0.0f, fog_end = 0.0f, fog_max = 1.0f;
    glm::vec3 fog_sky_tint{0.0f}; // the sky's mean light (SkyState::mean) times this adds to fog_color
    // The clouds: the cover of the fair-weather and the rain clouds (0..1); they are lit by the sun's and the moon's
    // lights above and the fill.
    float clouds = 0.0f;
    float rain_clouds = 0.0f;
    // How the clouds look and are lit (environment::CloudLook): x their radiance multiplier, y how much of the
    // textured base and upper layers shows, z the thin edges' light multiplier, w the share of dawn and sunset in
    // the hour; the sun's and the moon's transmission strengths and radii (degrees); the low sun's light multiplier,
    // its light on the clouds' bases, its warmth and its colour on their edges; the sun's and the sky's light on
    // them, the sky's tint of it and the contrast of the sun's; the twilight's strength on the side away from the
    // sun, the width of that side (degrees) and its ambient light; the twilight's tint and the moon's light on them.
    glm::vec4 cloud_look{0.0f}, cloud_transmission{0.0f}, cloud_sunset{0.0f}, cloud_day{0.0f}, cloud_twilight{0.0f},
        cloud_tint{0.0f};
    glm::vec3 fill_color{0.0f}; // the fill light: its colour and intensity apart
    float fill_intensity = 0.0f;
    // The fill that multiplies the clear sky's light (environment::State); 0: the fill is a light of its own.
    glm::vec3 sky_fill{0.0f};
    std::array<float, 3> cloud_turn{}; // the textured layers' turn about the vertical (radians: upper, base, rain)
    // The clear sky's grade where it is drawn (environment::SkyLook), as fs_fx_sky.sc's u_fxSky[37..43] take it; [1].w
    // 0: none. Not an input of ComputeSky either.
    std::array<glm::vec4, 7> sky_look{};
    // How far the generated layers have drifted and how fast they drift (metres, metres a second; x z: upper, base,
    // rain).
    std::array<glm::vec2, 3> cloud_shift{}, cloud_drift{};
};

// One textured cloud layer (texture_library.json's cloud_preset): two cubes (bgfx::TextureHandle::idx, 0xffff: no
// layer) holding its response to light from +x, +y, +z with its opacity, and from -x, -y, -z with its ambient
// response.
// A layer's cosine-weighted means over the sky above the horizon, as the drawn sky shades it (fs_fx_sky.sc
// fxShadeLayer): its opacity, and its responses and ambient response where it is opaque (times the radiance scale;
// +x and +z alike, so a turn about the vertical leaves them). What the sky's irradiance takes of the layer.
struct CloudMeans
{
    float opacity = 0.0f;
    glm::vec3 positive{0.0f}, negative{0.0f};
    float ambient = 0.0f;
};

struct CloudLayer
{
    uint16_t positive = 0xffff, negative = 0xffff;
    float radiance_scale = 1.0f;
    float ambient_scale = 1.0f;
    bool has_ambient = false; // the negative cube's alpha is the ambient response; else the mean of the six
    // Its means (MeasureCloudMeans); a generated base layer's are where it is opaque, its cover the weather's.
    CloudMeans means;
    bool generated = false;
    float cover_share = 1.0f; // a generated layer covers this share of the weather's cover
};
struct CloudLayers
{
    CloudLayer base, upper, rain;
    float ambient_strength = 0.0f; // the sky's light on them
    bool from_files = false;       // the game's own cloud layers (not generated)
    // The pattern of the base and upper layers the sky makes for a game without its own (GenerateClouds' seed).
    uint32_t seed = 0;
};

// Caribbean Legend 2.0's cloud terms (CloudFill's square root, dense clouds keeping their own light near the sun and
// the moon, the rain layer fading in evenly) light the clouds of a game whose layers are its own files and that is lit
// by its hours (sky_fill); a game with generated clouds keeps the older terms.
bool GameCloudTerms(const WeatherInput &weather, const CloudLayers &layers);

// The share of a pixel's cells of 1/2500 of a direction that hold no star (fs_fx_sky.sc fxStars): Caribbean Legend's
// engine's own setting.
inline constexpr float kStarDensity = 0.96f;

// The means of Caribbean Legend's cumulus and rain cubes' six-way responses where they are opaque, times their
// radiance scale (measured over their texels above the horizon): the generated layers' (cloud_cubes.hpp); and the
// strength of the fill's light on a game's cloud files under the older terms, its cloud presets'.
inline constexpr glm::vec3 kCumulusPositive{0.59f, 1.34f, 0.60f}, kCumulusNegative{0.54f, 1.40f, 0.56f};
inline constexpr glm::vec3 kRainPositive{0.12f, 1.02f, 0.10f}, kRainNegative{0.12f, 1.44f, 0.10f};
inline constexpr float kGeneratedCloudAmbient = 0.15f;
// The generated layers' detail below their texels (fs_fx_sky.sc fxCloudDetail): how far it moves a pixel's alpha about
// its layer's cut, as a share of the cut's edge.
inline constexpr float kGeneratedCloudDetail = 0.6f;

// The haze band's colour by azimuth: kHazeAzimuths colours round the horizon from +x towards +z (fs_fx_sky.sc).
inline constexpr int kHazeAzimuths = 8;

struct SkyState
{
    glm::vec3 sun_dir{0.0f, 1.0f, 0.0f};
    glm::vec3 horizon{0.5f, 0.6f, 0.7f}; // the sky round the horizon under its haze, on the display's scale (0..1)
    glm::vec3 dome{0.3f, 0.45f, 0.7f};   // linear, the cosine-weighted mean of the clear sky above
    // Linear, the same of the sky above with its clouds: Caribbean Legend's irradiance cube looking up, the light of a
    // face that looks up (environment::ResolveSkyFill).
    glm::vec3 irradiance{0.3f, 0.45f, 0.7f};
    // The same for a face turned sideways, by the mean over its azimuth (the sky under the horizon gives none): their
    // cube by direction weighs the bright band at the horizon there.
    glm::vec3 side{0.15f, 0.22f, 0.35f};
    glm::vec3 mean{0.3f, 0.45f, 0.7f}; // linear, the clear sky's mean over the whole sphere (the fog's sky colour)
    // Linear, the clear sky's light on a generated layer's cloud (its ambient response times this): the mean of the
    // light of a face looking up (dome) and of one looking sideways; 0 for a game's own layers.
    glm::vec3 cloud_light{0.0f};
    float fog_density = 0.003f;
    float fog_layer = 0.0f; // WeatherInput::fog_layer
    float night = 0.0f;     // 0 day .. 1 night
    // The fixed-function fog's haze (fx_aerial.sh u_fxHaze): [0] xyz the horizon's colour toward a direction over its
    // mean (both gamma 2, as the device's fog colour) less 1, w 1 - the fog's maximum opacity; [1] xyz the term in the
    // cosine of the direction's azimuth to the sun's, w the fog's start; [2] xyz the term in that cosine squared; [3]
    // xy the sun's horizontal direction (x, z). The colour terms are 0 unless the fog takes the horizon's colour
    // (WeatherInput::fog_from_horizon).
    std::array<glm::vec4, 4> haze_terms{};
    // The haze band's colour (linear) at each azimuth, under the rain clouds' cover.
    std::array<glm::vec3, kHazeAzimuths> haze{};
};

// The fill's intensity on a cloud seen against the atmosphere of luminance `sky_luma` (fxCloudShade multiplies it by
// the fill's colour): with GameCloudTerms weakened by the square root of that luminance (up to 1), else as it is.
float CloudFill(const WeatherInput &weather, float sky_luma, bool game_terms);

// A linear light times `exposure` on the display's scale as the drawn sky compresses it (fx_tonemap.sh fxCompressHdr).
glm::vec3 CompressHdr(glm::vec3 linear, float exposure);

// `layers`: the clouds the sky draws (their means and the strength of the sky's light on them).
SkyState ComputeSky(const WeatherInput &weather, const CloudLayers &layers);

// Whether the sky ComputeSky made from `computed` still stands for `weather`: the sun and the moon within
// kSkyStepDegrees of where they were, every other input within a relative kSkyStep of its value (the layers' turn is
// none of its inputs). A step of the sun at dusk changes the sky's light and its horizon by at most 0.5 %, at noon by
// 0.03 %: under one step of a display's 255. A field added to WeatherInput is compared here.
inline constexpr float kSkyStepDegrees = 0.05f, kSkyStep = 0.0025f;
bool SkyStill(const WeatherInput &computed, const WeatherInput &weather);

// The means of a layer's cubes (cloud_cubes.hpp, linear responses) as fxShadeLayer shades it without a cut.
CloudMeans MeasureCloudMeans(const CloudCube &cube, float ambient_scale, bool has_ambient);

// The tint fxCloudTopsTint gives a texel of a game's cloud files (CloudShade applies it):
// the part facing up warm on the side of a low sun, pale under a bright moon in view, the sheltered part cool.
glm::vec3 CloudTopsTint(const WeatherInput &weather, glm::vec3 positive, glm::vec3 negative, glm::vec3 view);

// A cloud of `layers` lit as fs_fx_sky.sc's fxCloudShade lights it (no layer turned, all its light reaching it): its
// six-way responses, opacity and ambient response, seen along `view` against the atmosphere `sky` there; a generated
// layer's also lit by `sky_light` (SkyState::cloud_light). rgb linear, a opacity.
glm::vec4 CloudShade(const WeatherInput &weather, const CloudLayers &layers, glm::vec3 positive, glm::vec3 negative,
                     float opacity, float ambient, glm::vec3 view, glm::vec3 sky, glm::vec3 sky_light);
// The sky along `dir` under the rain clouds' cover: the rain layer of means `rain` faded in by the cover, linear.
glm::vec3 SkyUnderRain(const WeatherInput &weather, const CloudLayers &layers, glm::vec3 dir, glm::vec3 sky_light);

// The atmosphere along a unit `dir` lit from `light`: the day's sky (`by_sun`) or the night's; w the extinction
// (optical depth) towards the light, red. fs_fx_sky.sc fxAtmosphere.
glm::vec4 SkyAtmosphere(const WeatherInput &weather, glm::vec3 dir, glm::vec3 light, bool by_sun);
// The sky about the sun and about the moon blended by the daylight (fxSkyAtmosphere), linear.
glm::vec3 ClearSkyRadiance(const WeatherInput &weather, glm::vec3 dir);
// The haze band's opacity at an elevation sine (fs_fx_sky.sc main).
float SkyHazeAmount(const WeatherInput &weather, float dir_y);

// ---- aerial perspective and height haze (shaders/include/fx_aerial.sh) ----
inline constexpr float kHazeLayerHeight = 60.0f;  // metres: the haze over the sea thins out by 1/e per this height
inline constexpr float kHazeDensityFactor = 3.0f; // density of the haze at sea level relative to the game's fog density

struct AerialUniforms
{
    std::array<std::array<float, 4>, 3> u_fxAerial{};
};
// `view` is the world -> view matrix (row-vector convention), `camera_height` the camera's y above the sea.
AerialUniforms ComputeAerial(const SkyState &sky, float camera_height, const std::array<float, 16> &view);
// fxAerialFog (fx_aerial.sh) for an emulator that keeps each draw's own fog colour and density: {haze density relative
// to the fog density at the eye's height (the layer only redistributes the fog with height), 1 / layer thickness}.
// A fog with a layer of its own (`fog_layer` > 0, its density the eye's) is all layer.
// Its desaturation is milder than fxAerial's (FX_AERIAL_FOG_DESATURATION in fx_aerial.sh): the game's palette stays.
inline constexpr float kAerialFogDesaturation = 0.3f;
std::array<float, 2> ComputeAerialFogHaze(float camera_height, float fog_layer);
// That fog with a mist on it: {density, haze density relative to it, 1 / layer thickness}, the form of a fog of
// `density` with the haze `haze` and, in the same layer, a mist of `mist` per metre at the eye's height that thins out
// by 1/e per `mist_layer` metres.
std::array<float, 3> AddMist(float density, const std::array<float, 2> &haze, float mist, float mist_layer);

} // namespace storm::fx
