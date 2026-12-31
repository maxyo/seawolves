// The scene environment evaluated from a game's data: the periods of the day, the hourly lighting presets, the
// scripts' weather of the day (README.md).
#pragma once

#include "storm/environment/state.hpp"
#include "storm/scene_data/scene_data.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace storm::environment
{

// Two neighbouring periods and the share of the second.
struct PeriodMix
{
    int from = scene_data::kNight, to = scene_data::kNight;
    float t = 0.0f;
};
// Before the first transition and after the last it is night; inside a transition the periods blend by smoothstep.
PeriodMix MixPeriods(const scene_data::TransitionHours &hours, float hour);
// Each period's share in a mix (State::periods).
std::array<float, scene_data::kPeriods> PeriodShares(const PeriodMix &mix);
// The periods by the sun on its arc, for a game lit by its hours: day while the sun stands kDayAbove degrees or more
// above the horizon; towards the sunset (in the morning: from the dawn) as it sinks to the horizon, where the sunset
// stands alone; night from kNightBelow degrees under it (civil twilight's end). `elevation` is the sine of the sun's
// height (Celestial::sun_dir.y); `morning` whether the sun is on the rising half of its day.
inline constexpr float kDayAbove = 12.0f, kNightBelow = -6.0f;
PeriodMix SunPeriods(float elevation, bool morning);

struct Celestial
{
    glm::vec3 sun_dir{0.0f, 1.0f, 0.0f}, moon_dir{0.0f, -1.0f, 0.0f};
    float sun_weight = 1.0f;  // the sun's share of the direct light: it hands over to the moon at the day's ends
    float twilight = 1.0f;    // daylight in the sky
    float shadow_fade = 1.0f; // the shadows fade out while the light that casts them changes
    bool moon_shadows = false;
};
// The hours the sun rises and sets on its arc (Caribbean Legend's), for every game lit by its hours.
inline constexpr float kSunriseHour = 6.0f, kSunsetHour = 20.0f;
// A body's way over the sky in degrees: its elevation at its noon and the azimuth of its arc's plane.
struct SkyArc
{
    float height = 0.0f, azimuth = 0.0f;
};
// Over the open sea Caribbean Legend's sun passes the zenith whatever its data's sun_height is.
inline constexpr SkyArc kOpenSeaSun{90.0f, 0.0f};
// The sun's day is kSunriseHour..kSunsetHour.
Celestial EvaluateCelestial(const scene_data::CelestialTimes &times, float hour, SkyArc sun, SkyArc moon);

// Caribbean Legend's own cloud periods, for a game whose atmosphere gives none.
const std::array<scene_data::CloudPeriod, scene_data::kPeriods> &EngineCloudPeriods();
// Degrees per second a layer turns per unit of its rotation speed: Caribbean Legend turns a layer by 0.06 degrees per
// unit of its clock, which runs 1/350 per millisecond.
inline constexpr float kCloudSpinPerSpeed = 0.06f * 1000.0f / 350.0f;
// The atmosphere's textured clouds when they name cloud files; nullptr when the sky generates its layers.
const scene_data::TexturedClouds *CloudFiles(const scene_data::Atmosphere *atmosphere);
// How the layers the sky generates drift over the sea (metres a second on the plane, x and z: upper, base, rain) in
// the wind `dir` (where it blows to) of `speed` (the scripts' units, about metres per second): the base and rain
// clouds with the wind, kCloudWindShare of its speed (the wind at the clouds' height is stronger than at the sea's);
// the upper layer in the wind aloft, veered kUpperVeer degrees from it and kUpperWindShare times as fast.
inline constexpr float kCloudWindShare = 1.3f, kUpperWindShare = 2.0f, kUpperVeer = 40.0f;
std::array<glm::vec2, 3> WindCloudDrift(glm::vec2 dir, float speed);
// The clouds' look in a mix of the periods.
CloudLook EvaluateCloudLook(const std::array<scene_data::CloudPeriod, scene_data::kPeriods> &periods,
                            const PeriodMix &mix);

// A preset's 24 hours with the absent ones filled in between the present neighbours on the 24-hour circle; nullopt
// when no hour is present.
using Hours = std::array<scene_data::LightingHour, 24>;
std::optional<Hours> CompleteHours(const scene_data::LightingPreset &preset);

// One hour of the scripts' weather of the day (WeatherState).
struct WeatherHour
{
    float cloud_density = 0.0f;
    float rain_intensity = 0.0f;
    bool rain = false, storm = false, tornado = false, rainbow = false, lightning = false;
    std::string preset;     // the rain preset of the hour; empty: none (the scripts write a number, 0, for none)
    float post_rain = 0.0f; // an hour without rain after one with: the previous hour's rain intensity
};

// Where in a WeatherState row each value is (the scripts' WS_* defines).
struct WeatherFields
{
    int cloud_density, preset, rain_intensity, rain, storm, tornado, rainbow, lightning;
};

// Hours 0..23 of the day and hour 24 (the next day's first), each a row of the scripts' strings, and the rain
// intensity of the hour before the day (fWhrPreRain). An entry that is not a number is reported by `error`.
struct WeatherDay
{
    std::array<WeatherHour, 25> hours;
    float pre_rain = 0.0f;
};
WeatherDay ParseWeatherDay(std::span<const std::array<std::string, 16>, 25> rows, const WeatherFields &fields,
                           float pre_rain, const std::function<void(const std::string &)> &error);

// The hour table the light is taken from: a place's preset with its rain presets laid over the hours that rain.
struct HourTable
{
    Hours hours;
    std::array<bool, 24> rain{}; // the hour's light comes from a rain preset
    Hours clear;                 // the place's own hours, before any rain preset is laid over them
};
// `rain_preset` finds a rain preset by name (nullptr: none of that name, the caller reports it). At sea "<name>_sea"
// is asked for first and "<name>" where the game has no sea variant (Caribbean Legend ships one for every rain type
// but the storm's). A rain preset replaces the sun, ambient, shadow and fog density of its hours, and none
// is used where `rain_allowed` is false (interiors, places without rain).
HourTable BuildHourTable(const Hours &base, const WeatherDay *weather, bool sea, bool rain_allowed,
                         const std::function<const Hours *(const std::string &)> &rain_preset);

// The rain of a game whose scripts give no weather rows of the day, as it falls now: its strength, the share of it
// that is a storm, and the rain presets that light each (nullptr: none of that name, the caller reports it). The
// rain's light lies over the place's hour by the strength, the storm's over that by its share.
struct RainNow
{
    float rain = 0.0f, storm = 0.0f; // 0..1
    const Hours *rain_light = nullptr, *storm_light = nullptr;
};

// The wetness where the rain is known only as it falls (RainNow): at least the rain's strength while it rains,
// drying as WetnessAfter over the game's hours that passed (a skip of hours dries too), so a rain that thins out
// leaves the place as wet as it made it.
class RainWetness
{
  public:
    // `rain` the state's rain now, `hour` the game's hour (0..24).
    float Update(float rain, float hour);

  private:
    float level_ = 0.0f;
    float hour_ = -1.0f; // the previous update's (< 0: none yet)
};

// How a game's own engine shades with its data: the same keys of its files stand for other formulas in one build of a
// game than in another (WEATHER finds it by the game's files, environment_data).
struct ShadingModel
{
    bool camera_by_luminance = false;    // CameraGrade::by_luminance
    bool fill_diffuse_sky_only = false;  // State::fill_diffuse_sky_only
    bool occlusion_ambient_only = false; // State::occlusion_ambient_only
};

// A game camera's ACES grade; none for a tone mapping the renderer does not know (scene_data reports its type).
std::optional<CameraGrade> Grade(const scene_data::ToneMapping &camera, const ShadingModel &shading);

// Everything a frame's state comes from. The other pointers may be null when the game has no such data.

struct Inputs
{
    const scene_data::TimeOfDay &time_of_day;
    const scene_data::Atmosphere *atmosphere = nullptr;
    const scene_data::ToneMapping *camera = nullptr; // the game's camera where the time of day does not grade
    const HourTable *table = nullptr;
    const WeatherDay *weather = nullptr;
    const RainNow *rain_now = nullptr; // where `weather` is null
    std::optional<SkyArc> sun_arc{};   // the sun's own arc; none: the time of day's, which is the moon's always
    ShadingModel shading{};
    float hour = 12.0f;
    float wind_speed = 0.0f;        // drifts the generated cloud layers (WindCloudDrift)
    glm::vec2 wind_dir{0.0f, 1.0f}; // where the wind blows to (x, z)
    bool sky = true;                // the sky lights the place, and is drawn
    bool sky_behind = false;        // where it does not light the place it is drawn all the same (State::sky_drawn)
    bool inside = false;            // the period's interior camera shows the place (tod.enabled), else its outdoor one
    bool ambient_light = true;      // State::ambient_light
    bool sea = false;
    // The half sizes of the sun's and the moon's sprites the game's scripts give its sun glow (State::sun_size,
    // moon_size); a game lit by its periods draws its sky's own.
    glm::vec2 disc_sizes{0.0f};
};
State Evaluate(const Inputs &in);

// A lightning's flash, shaped as Caribbean Legend shapes it: over its seconds one or two pulses, each rising
// over a tenth of its share and falling over the rest. It multiplies the sky's light and the fill by
// 1 + pulse * (peak - 1), the peak 40 at night. By day (6 to 19 o'clock) the flash message's peak is 0.5, as in
// Caribbean Legend; a bolt of the old lightning entity leaves sky and fill alone by day, its own sprite being the
// flash.
class LightningFlash
{
  public:
    enum class Source
    {
        Message, // the rain's flash message, sent by the game with its bolt effect
        Bolt,    // a bolt of the lightning entity
    };
    // A flash asked for while one runs is not started.
    void Start(float seconds, int pulses, Source source);
    // The multiplier after `seconds` more at `hour`; 1 without a flash.
    float Advance(float seconds, float hour);

  private:
    float time_ = 0.0f, duration_ = 0.0f;
    int pulses_ = 0;
    Source source_ = Source::Message;
};
// The flash on a frame's state: the sky's radiances, the fill the clouds take and the fill added apart from the sky
// (the fill the drawn sky gives follows its radiances).
void ApplyFlash(State &state, float multiplier);

// The wind's gusts, as Caribbean Legend makes them while an hour rains: the gain rises to a peak of 1.3..1.5
// over 10..15 s, holds it 4..8 s, falls back to 1 over 4..8 s and waits 30..50 s; without rain it is 1 (a gust under
// way finishes). The durations and peaks are drawn from `seed`'s generator.
class WindGusts
{
  public:
    explicit WindGusts(uint32_t seed = 1) : random_(seed)
    {
    }
    // The gain after `seconds` more.
    float Advance(float seconds, bool raining);

  private:
    enum class Phase : uint8_t
    {
        Rise,
        Hold,
        Fall,
        Wait,
    };
    float Random(float lo, float hi);
    void Enter(Phase phase);
    Phase phase_ = Phase::Wait;
    float time_ = 0.0f, duration_ = 0.0f, peak_ = 1.0f, gain_ = 1.0f;
    uint32_t random_;
};

} // namespace storm::environment
