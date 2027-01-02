// The scene environment of one frame: light, sky, haze, fog, clouds and rain (README.md). The weather fills it, the
// renderer draws with it.
#pragma once

#include <storm_glm.h>

#include <algorithm>
#include <array>
#include <optional>

namespace storm::environment
{

// How the clouds look and are lit in this hour (the periods of Caribbean Legend's textured clouds, blended; the
// defaults are the game's own day). Radii and widths in degrees.
struct CloudLook
{
    float intensity = 2.09f; // their radiance multiplier
    float opacity = 0.28f;   // how much of the base and upper layers shows
    float edge = 0.96f;      // the thin edges' light multiplier
    float twilight = 0.0f;   // the share of dawn and sunset in the hour's blend
    float sun_transmission = 1.96f, moon_transmission = 5.13f;
    float sun_radius = 19.1f, moon_radius = 15.1f;
    float sun_intensity = 1.05f, ambient_intensity = 3.22f, sky_tint = 0.63f, contrast = 1.59f;
    float twilight_sun = 0.98f, twilight_base = 2.12f, twilight_warmth = 1.0f, twilight_edge = 0.22f;
    float twilight_opposite = 0.76f, twilight_width = 130.9f, twilight_ambient = 1.42f;
    glm::vec3 twilight_tint{0.4196f, 0.5098f, 0.6824f};
    float moon_intensity = 1.0f;
};

// The camera's ACES tone curve and grade (a game's data of "type": "aces": the period's or the game's own); its
// exposure is in State::exposure.
struct CameraGrade
{
    bool by_luminance = false; // its contrast and tone curve work on the luminance (fx::AcesCamera)
    float contrast = 1.0f, saturation = 1.0f, temperature = 0.0f, tint = 0.0f;
    glm::vec3 color_filter{1.0f}, lift{0.0f}, gamma{1.0f}, gain{1.0f};
};

// The clear sky's grade where it is drawn, under its discs and clouds: what a game's authors made of the air's own
// colours. The light the sky gives, its reflections, the haze and the fog keep the ungraded sky. Angles in degrees.
struct SkyLook
{
    glm::vec3 tint{1.0f};
    float saturation = 1.0f, contrast = 1.0f, exposure_ev = 0.0f; // the contrast about 0.18
    // A gradient from the horizon's colour to the zenith's, reached at its height, recolours the sky by its strength.
    glm::vec3 zenith{1.0f}, horizon{1.0f};
    float gradient = 0.0f, gradient_height = 0.0f, gradient_power = 0.0f;
    // Under a low sun a band at the horizon takes one colour on the sun's side and another on the far side.
    glm::vec3 sunset{1.0f}, opposite{1.0f};
    float sunset_strength = 0.0f, opposite_strength = 0.0f, sunset_height = 0.0f, sunset_width = 0.0f;
    float glow = 0.0f, glow_radius = 0.0f; // the sky brightens about a low sun
};

inline constexpr float kMistLayer = 14.0f; // metres (State::mist)

// Colours are linear. A light's colour carries its intensity in scene units; `exposure` brings the scene to the
// display.
struct State
{
    float hour = 12.0f; // 0..24
    // The hour's share of each period of the day (dawn, day, sunset, night; scene_data::Period), by the game's
    // transition hours (the engine's for a game without them): what per-period data blends with.
    std::array<float, 4> periods{0.0f, 0.0f, 0.0f, 1.0f};
    bool sky = true;       // open to the sky: the sun or moon lights the place (false: an interior)
    bool sky_drawn = true; // a sky is drawn: also round an interior, behind its windows and gun ports
    bool sea = false;      // the open sea (its fog profile)
    // The fixed-function materials the game's scripts and inis set (D3DMATERIAL: rigging.ini's sails) apply. A game
    // whose data lights its scenes by the hour (time_of_day.json) shades every model by its textures in its own
    // engine's material pass, which takes no such material: false.
    bool legacy_materials = true;

    // The sun and the moon, also below the horizon (world, y up, towards them).
    glm::vec3 sun_dir{0.0f, 1.0f, 0.0f};
    glm::vec3 moon_dir{0.0f, -1.0f, 0.0f};
    float twilight = 1.0f; // daylight in the sky: 1 day .. 0 night (stars)
    // Each body's own light (its disc's tint), whether or not it casts; and the half size of its disc's sprite (the
    // tangent of the angle from its centre to its edge; 0: no disc).
    glm::vec3 sun_light{0.0f}, moon_light{0.0f};
    float sun_size = 0.0f, moon_size = 0.0f;

    // The direct light: the sun, or the moon at night.
    glm::vec3 light_dir{0.0f, 1.0f, 0.0f};
    glm::vec3 light_color{0.0f};
    // What surfaces take of the direct light (SurfaceLight): a game lit by its hours multiplies its sun's and moon's
    // light by 10 in its material pass and divides the albedo's diffuse term by pi, so 10 / pi in our terms (no 1 / pi
    // in our diffuse, a highlight lobe times pi); 1 for the scripts' weather. The sea's glare takes water_light without
    // the 10: that engine's sea lights itself by its own sun.
    float surface_scale = 1.0f;
    // The sun's or moon's light the sea's glare takes, in the units of the time of day's periods its look was made
    // for: their sun and moon seen at their camera's exposure, brought to this frame's exposure. A game lit by its
    // periods: light_color. A game lit by its places' hours (time of day not enabled) lights its surfaces by the
    // hours' fixed-function colours at exposure 1, darker than the periods' sky its water mirrors: outdoors its glare
    // takes the periods' sun and moon (sun_light + moon_light) times their exposure over the hour's.
    glm::vec3 water_light{0.0f};
    bool light_is_sun = true; // the sun is the direct light and stands above the horizon
    // The direct light casts shadows: the sun above the horizon, or by night the moon where a game lit by its hours
    // gives it the shadows (Caribbean Legend's celestial shadow hours); the scripts' weather: the sun only.
    bool light_shadows = true;
    float shadow_strength = 1.0f; // 0 none .. 1 full

    // Whether the fill below lights the place. False: a room lit by its probes, windows and lamps alone; the fill then
    // only gives its windows their colour, and stands in for the probes on draws without a game material (renderer:
    // Lighting::set_environment).
    bool ambient_light = true;
    glm::vec3 ambient{0.0f};   // the fill light from every side
    glm::vec3 sky_light{0.0f}; // light from the drawn sky onto upward faces, on top of the ambient (0: none)
    glm::vec3 ground{0.0f};    // light from the ground onto downward faces, on top of the ambient (0: none)
    // The drawn sky's light on a face turned sideways (by its azimuth's mean), on top of the ambient; with
    // sky_by_direction a face takes the sky by its direction, sky_light straight up to sky_side sideways, and the
    // ground's bounce by its own cosine (ResolveSkyFill).
    glm::vec3 sky_side{0.0f};
    bool sky_by_direction = false;
    // The fill the drawn sky gives (renderer: ResolveSkyFill): sky_fill times the cosine-weighted mean of the sky
    // above, tinted by sky_tint, onto upward faces; onto downward ones ground_fill times that mean's luminance.
    glm::vec3 sky_fill{0.0f}, sky_tint{1.0f}, ground_fill{0.0f};
    // The fill multiplies the sky's diffuse light alone: the ground bounces the untinted sky's luminance times
    // ground_fill whatever the fill is, and a surface mirrors the sky as it is drawn (false: the fill and the tint go
    // into both).
    bool fill_diffuse_sky_only = false;
    // A material's own occlusion shades the ambient alone; false: its direct light too, down to a tenth (a tree's
    // leaves always so).
    bool occlusion_ambient_only = false;
    // What a surface mirrors of the sky light above over what its diffuse takes (ResolveSkyFill): 1, or 1 over the
    // fill and the tint.
    glm::vec3 sky_reflection{1.0f};
    // The fill light's colour and intensity apart (the clouds' ambient light takes them so).
    glm::vec3 fill_color{0.0f};
    float fill_intensity = 0.0f;
    float exposure = 1.0f;            // scene -> display
    std::optional<CameraGrade> grade; // none: the renderer grades the place by its own moods

    // The radiance the sky's air scatters by day and by night; the defaults are Caribbean Legend's own,
    // for a game whose data has none.
    glm::vec3 sky_day{2.0f};
    glm::vec3 sky_night{0.01f, 0.02f, 0.025f};

    std::optional<SkyLook> sky_look; // none: the sky is drawn as it is

    // The haze band where sky meets sea.
    glm::vec3 haze_color{0.0f};
    float haze = 0.0f;          // its opacity at the horizon, 0 none
    float haze_height = 0.15f;  // the sine of the band's height above the horizon
    float haze_edge = 1.0f;     // the share of that height its edge fades over
    float haze_sample = 0.0f;   // radians: the elevation the sky's colour is taken at
    bool haze_from_sky = false; // the band takes the sky's colour there times haze_color

    // Exponential fog, thinning with height: density per metre at fog_base, falling by 1/e per fog_layer metres above
    // it (0: the same at every height). The fog begins fog_start metres from the eye and covers at most fog_max; the
    // sky stands fog_end metres away in it (0: the fog leaves the sky clear).
    glm::vec3 fog_color{0.0f};
    float fog_density = 0.0f;
    float fog_base = 0.0f, fog_layer = 0.0f;
    float fog_start = 0.0f, fog_end = 0.0f, fog_max = 1.0f;
    glm::vec3 fog_sky_tint{0.0f}; // the clear sky's mean light (over the sphere), times this, adds to the fog's colour
    // The fog takes the drawn sky's colour round the horizon instead of fog_color and fog_sky_tint: a game lit by its
    // places' hours made its hours' fog colours for the painted skies the one sky replaces, so far land fogged in
    // them would stand out against this sky (a beige night, a blue noon) instead of fading into it.
    bool fog_from_horizon = false;

    // Clouds: how much of the sky the fair-weather clouds and the rain clouds cover, 0..1 (with cloud textures the
    // base layer's own opacity stands for `clouds`); how fast the layers turn about the vertical (degrees per second:
    // upper, base, rain) and how far they have (radians, WEATHER adds it up).
    float clouds = 0.0f;
    float rain_clouds = 0.0f;
    // The share of the sun's or moon's disc the sky shows: the rain clouds hide it, the fair-weather clouds drift past.
    // The sky's sun sprite, the sea's glint and the light on the wakes all follow it.
    float DiscShown() const
    {
        return 1.0f - std::clamp(rain_clouds, 0.0f, 1.0f);
    }
    std::array<float, 3> cloud_spin{}, cloud_turn{};
    // How fast the generated layers drift over the plane (metres a second, x and z: upper, base, rain) and how far they
    // have (metres, WEATHER adds it up). A game's own cloud files turn instead.
    std::array<glm::vec2, 3> cloud_drift{}, cloud_shift{};
    // The morning mist lying over the sea and the low land: what it takes from a view per metre at the sea's level,
    // falling by 1/e per kMistLayer metres above it; on top of the fog, in its colour. 0: none.
    float mist = 0.0f;
    float fog_grey = 0.0f; // the share of its colour the mist takes from the fog: droplets scatter every colour alike
    // The share of the sky the fair-weather clouds cover for their shadows on the land and the sea (`clouds`, or what
    // a game's own cloud files show whatever that is), and the shadows' drift and way, which follow the wind under
    // every kind of cloud.
    float cloud_shade_cover = 0.0f;
    glm::vec2 cloud_shade_drift{0.0f};
    glm::dvec2 cloud_shade_shift{0.0};
    CloudLook cloud_look;

    float overcast = 0.0f; // 0 clear .. 1 storm
    float rain = 0.0f;     // falling now, 0..1
    float wetness = 0.0f;  // how wet the place outdoors is, 0..1 (WetnessAfter)
    bool lightning = false, tornado = false, rainbow = false;

    // The wind: the direction it blows to (x, z; the scripts' angle a as (sin a, cos a), as every engine part reads
    // it), its speed in the scripts' units and the gusts' gain (WindGusts).
    glm::vec2 wind_dir{0.0f, 1.0f};
    float wind_speed = 0.0f;
    float wind_gust = 1.0f;

    // The hour's bloom and emission (the lit materials and the post chain read these).
    float bloom_intensity = 0.0f, bloom_threshold = 0.0f, bloom_soft = 0.0f;
    float emission = 1.0f;

    // The sun's or moon's shafts (scene_data::LightShafts of the hour's period): off while `shaft_intensity` is 0.
    float shaft_intensity = 0.0f, shaft_length = 1.0f, shaft_falloff = 0.0f;
    float shaft_radius = 0.0f, shaft_near_fade = 0.0f;
};

// Caribbean Legend's wetness: while an hour rains it is the rain's strength; once the rain stopped it dries
// by a third per game hour from where it was. `left` the wetness when the rain stopped, `hours` since then.
inline float WetnessAfter(float left, float hours)
{
    return glm::max(left - hours / 3.0f, 0.0f);
}

// How hard the wind blows for what it moves, 0..1: Caribbean Legend's scale, speed 7 to 18.
inline float WindStrength(float speed)
{
    return glm::clamp((speed - 7.0f) / 11.0f, 0.0f, 1.0f);
}

// Adds the drawn sky's fill to `state`'s sky light and ground: `dome` is the cosine-weighted mean of the sky above
// (linear) and `side` the same for a face turned sideways. Caribbean Legend filters its irradiance cube from a sky
// pass that leaves the lower hemisphere black (sky_reflection's environment pass), takes it by the face's direction,
// and adds the ground analytically by the luminance of the light straight above (its diffuse hemisphere term).
// With fill_diffuse_sky_only the ground takes that luminance before the fill and the tint.
inline void ResolveSkyFill(State &state, const glm::vec3 &dome, const glm::vec3 &side)
{
    const glm::vec3 fill = state.sky_fill * state.sky_tint, luma(0.2126f, 0.7152f, 0.0722f);
    state.sky_light += fill * dome;
    state.sky_side += fill * side;
    if (state.fill_diffuse_sky_only)
    {
        state.ground += state.ground_fill * glm::dot(dome, luma);
        for (int i = 0; i < 3; ++i)
            state.sky_reflection[i] = fill[i] > 0.0f ? 1.0f / fill[i] : 0.0f; // no fill: no sky light to scale back
    }
    else
        state.ground += state.sky_fill * state.ground_fill * glm::dot(dome * state.sky_tint, luma);
    state.sky_by_direction = state.sky_fill != glm::vec3(0.0f);
}

// The fill on a face that looks sideways: the sky it sees and half the ground. One ambient for every face (the
// fixed-function device's, a lit model's flat ambient) takes this, not the sky's light that only a face looking
// straight up receives.
inline glm::vec3 SideAmbient(const State &state)
{
    return state.ambient + (state.sky_by_direction ? state.sky_side : 0.5f * state.sky_light) + 0.5f * state.ground;
}

// The direct light on a surface of the scene (a material, a sail as canvas): light_color times surface_scale.
inline glm::vec3 SurfaceLight(const State &state)
{
    return state.light_color * state.surface_scale;
}

// A light for the legacy fixed-function pipeline, whose colours stop at 1: exposed, then scaled down until no
// channel exceeds 1, so its hue stays.
inline glm::vec3 DisplayLight(const glm::vec3 &linear, float exposure)
{
    const glm::vec3 c = glm::max(linear * exposure, glm::vec3(0.0f));
    const float peak = glm::max(c.x, glm::max(c.y, c.z));
    return peak > 1.0f ? c / peak : c;
}

} // namespace storm::environment
