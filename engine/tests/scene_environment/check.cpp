// The scene environment's evaluation (src/libs/scene_environment) on data written here and on the engine's own data
// (src/libs/weather/data); "[corpus]": every lighting and rain preset of the installed game in $STORM_GAME_DIR
// evaluated for every hour (not run without a game that has a time of day), and the engine's changes to its data.
#include "storm/environment/evaluate.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include <catch2/catch.hpp>

using namespace storm;
using namespace storm::environment;

namespace
{
scene_data::TimeOfDay Day()
{
    scene_data::TimeOfDay tod;
    tod.version = 1;
    tod.enabled = true;
    tod.transition_hours = {5, 7, 8, 10, 17, 18, 19, 21};
    tod.celestial = {2.0f, 0.5f, 0.5f, 6.25f, 20.0f, 1.0f, 1.0f};
    const scene_data::Rgb white{1, 1, 1};
    for (auto &p : tod.periods)
    {
        p.light_color = white;
        p.sky_day_radiance = white;
        p.sky_night_radiance = {0.01f, 0.02f, 0.03f};
        p.sky_fill_color = white;
        p.sky_fill_intensity = 1.0f;
        p.diffuse_sky_tint = white;
        p.ground_color = white;
    }
    tod.periods[scene_data::kDawn].light_intensity = 1.0f;
    tod.periods[scene_data::kDay].light_intensity = 3.0f;
    tod.periods[scene_data::kSunset].light_intensity = 0.5f;
    tod.periods[scene_data::kNight].light_intensity = 0.1f;
    tod.periods[scene_data::kNight].light_color = {0.2f, 0.4f, 1.0f};
    tod.periods[scene_data::kDawn].base_exposure = 2.0f;
    tod.periods[scene_data::kDay].base_exposure = 2.0f;
    tod.periods[scene_data::kSunset].base_exposure = 1.0f;
    tod.periods[scene_data::kNight].base_exposure = 4.0f;
    return tod;
}

scene_data::LightingHour Hour(float sun, float exposure)
{
    scene_data::LightingHour h;
    h.sun_color = {1, 1, 1};
    h.sun_intensity = sun;
    h.ambient_color = {1, 1, 1};
    h.ambient_intensity = sun;
    h.exposure = exposure;
    return h;
}

Hours Flat(float sun)
{
    Hours hours;
    hours.fill(Hour(sun, 1.0f));
    return hours;
}

WeatherFields Fields()
{
    return {2, 3, 4, 5, 6, 7, 8, 9}; // the columns of the scripts' rows
}

// A day of the scripts' weather: `rain` hours rain at `intensity` with preset `preset`.
WeatherDay Weather(std::initializer_list<int> rain, float intensity, const std::string &preset, float pre_rain = 0)
{
    std::array<std::array<std::string, 16>, 25> rows;
    for (auto &row : rows)
    {
        row.fill("0");
        row[2] = "2.5"; // the cloud density
    }
    for (const int h : rain)
    {
        rows[size_t(h)][3] = preset;
        rows[size_t(h)][4] = std::to_string(intensity);
        rows[size_t(h)][5] = "1";
    }
    return ParseWeatherDay(rows, Fields(), pre_rain, [](const std::string &e) { FAIL(e); });
}

std::string ReadFile(const std::filesystem::path &path)
{
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

bool Finite(const glm::vec3 &v)
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
} // namespace

TEST_CASE("periods of the day")
{
    const scene_data::TransitionHours t = {5, 7, 8, 10, 17, 18, 19, 21};
    const auto at = [&](float hour) { return MixPeriods(t, hour); };
    CHECK((at(3).from == scene_data::kNight && at(3).to == scene_data::kNight));
    CHECK((at(6).from == scene_data::kNight && at(6).to == scene_data::kDawn && at(6).t == Approx(0.5f)));
    CHECK((at(7.5f).from == scene_data::kDawn && at(7.5f).to == scene_data::kDawn));
    CHECK((at(9).from == scene_data::kDawn && at(9).to == scene_data::kDay && at(9).t == Approx(0.5f)));
    CHECK(at(9.5f).t == Approx(0.84375f)); // smoothstep of 0.75
    CHECK((at(12).from == scene_data::kDay && at(12).to == scene_data::kDay));
    CHECK((at(20).from == scene_data::kSunset && at(20).to == scene_data::kNight && at(20).t == Approx(0.5f)));
    CHECK((at(22).from == scene_data::kNight && at(22).to == scene_data::kNight));
    // Hours wrap: -2 is 22, 30 is 6.
    CHECK((at(-2).from == scene_data::kNight && at(-2).to == scene_data::kNight));
    CHECK((at(30).to == scene_data::kDawn && at(30).t == Approx(0.5f)));
}

// The sun and the moon on one arc.
Celestial CelestialAt(const scene_data::CelestialTimes &times, float hour, SkyArc arc)
{
    return EvaluateCelestial(times, hour, arc, arc);
}

TEST_CASE("sun and moon")
{
    const scene_data::CelestialTimes times{2.0f, 0.5f, 0.5f, 6.25f, 20.0f, 1.0f, 1.0f};
    const Celestial noon = CelestialAt(times, 13.0f, {90.0f, 0.0f});
    CHECK(noon.sun_dir.y == Approx(1.0f));
    CHECK((noon.sun_weight == Approx(1.0f) && noon.twilight == Approx(1.0f) && !noon.moon_shadows));
    CHECK(noon.moon_dir.y < 0.0f);
    const Celestial tilted = CelestialAt(times, 13.0f, {30.0f, 0.0f});
    CHECK(tilted.sun_dir.y == Approx(0.5f));
    CHECK(CelestialAt(times, 6.0f, {90.0f, 0.0f}).sun_dir.y == Approx(0.0f).margin(1e-6));
    CHECK(CelestialAt(times, 9.5f, {90.0f, 0.0f}).sun_dir.y == Approx(std::sin(glm::pi<float>() * 0.25f)));
    const Celestial night = CelestialAt(times, 2.0f, {90.0f, 0.0f});
    CHECK((night.sun_dir.y < 0.0f && night.moon_dir.y > 0.0f && night.moon_shadows));
    CHECK((night.sun_weight == 0.0f && night.twilight == 0.0f));
    CHECK(CelestialAt(times, 22.0f, {90.0f, 0.0f}).moon_shadows); // from the evening shadow hour
    CHECK(!CelestialAt(times, 19.0f, {90.0f, 0.0f}).moon_shadows);
    // The sun hands over to the moon within handoff hours of sunset; the sky darkens within twilight hours of it.
    CHECK(CelestialAt(times, 19.75f, {90.0f, 0.0f}).sun_weight == Approx(0.5f));
    CHECK(CelestialAt(times, 20.0f, {90.0f, 0.0f}).twilight == Approx(0.5f));
    CHECK(CelestialAt(times, 19.4f, {90.0f, 0.0f}).twilight == Approx(1.0f));
    // The shadows fade out at the hour they pass to the moon and back over the fade's minutes.
    CHECK(CelestialAt(times, 20.0f, {90.0f, 0.0f}).shadow_fade == Approx(0.0f));
    CHECK(CelestialAt(times, 20.5f, {90.0f, 0.0f}).shadow_fade == Approx(1.0f));
    // The azimuth turns the arc about the vertical.
    const Celestial turned = CelestialAt(times, 9.5f, {90.0f, 90.0f});
    const Celestial plain = CelestialAt(times, 9.5f, {90.0f, 0.0f});
    CHECK((turned.sun_dir.y == Approx(plain.sun_dir.y) && std::fabs(turned.sun_dir.z) == Approx(plain.sun_dir.x)));
}

TEST_CASE("a sun with an arc of its own")
{
    scene_data::TimeOfDay tod = Day();
    tod.sun_height = 30.0f;
    Inputs in{tod};
    in.hour = 13.0f;
    CHECK(Evaluate(in).sun_dir.y == Approx(0.5f));
    in.sun_arc = kOpenSeaSun;
    CHECK(Evaluate(in).sun_dir.y == Approx(1.0f));
    CHECK(Evaluate(in).light_dir.y == Approx(1.0f));
    in.hour = 1.0f; // the moon keeps the time of day's
    const State own = Evaluate(in);
    in.sun_arc.reset();
    CHECK((own.moon_dir == Evaluate(in).moon_dir && own.moon_dir.y < 0.6f));
}

TEST_CASE("absent hours of a preset")
{
    scene_data::LightingPreset preset;
    CHECK(!CompleteHours(preset));
    preset.hours[6] = Hour(1.0f, 2.0f);
    preset.hours[6]->hdr_texture = "morning.hdr";
    preset.hours[18] = Hour(3.0f, 2.0f);
    preset.hours[18]->fog = scene_data::Fog{{0.5f, 0.5f, 0.5f}, 4.0f};
    const std::optional<Hours> hours = CompleteHours(preset);
    REQUIRE(hours);
    CHECK((*hours)[6].sun_intensity == 1.0f);
    CHECK((*hours)[12].sun_intensity == Approx(2.0f));
    CHECK((*hours)[9].sun_intensity == Approx(1.5f));
    CHECK((*hours)[0].sun_intensity == Approx(2.0f)); // half way from 18 to 6 across midnight
    CHECK((*hours)[21].sun_intensity == Approx(2.5f));
    CHECK((*hours)[12].exposure == 1.0f); // not interpolated
    CHECK((*hours)[12].hdr_texture == "morning.hdr");
    REQUIRE((*hours)[12].fog);
    CHECK(((*hours)[12].fog->density == Approx(2.0f) && (*hours)[12].fog->color[0] == 0.5f));

    scene_data::LightingPreset one;
    one.hours[3] = Hour(0.7f, 1.0f);
    const std::optional<Hours> same = CompleteHours(one);
    REQUIRE(same);
    CHECK(((*same)[0].sun_intensity == 0.7f && (*same)[23].sun_intensity == 0.7f));
}

TEST_CASE("the scripts' weather of the day")
{
    const WeatherDay day = Weather({3, 4}, 0.8f, "rain_2", 0.4f);
    CHECK((day.hours[3].rain && day.hours[3].preset == "rain_2" && day.hours[3].rain_intensity == Approx(0.8f)));
    CHECK((!day.hours[2].rain && day.hours[2].preset.empty() && day.hours[2].cloud_density == 2.5f));
    CHECK(day.hours[5].post_rain == Approx(0.8f));
    CHECK(day.hours[4].post_rain == 0.0f);
    CHECK(day.hours[0].post_rain == Approx(0.4f));
    std::array<std::array<std::string, 16>, 25> rows;
    for (auto &row : rows)
        row.fill("0");
    rows[7][2] = "dense";
    int errors = 0;
    ParseWeatherDay(rows, Fields(), 0.0f, [&](const std::string &) { ++errors; });
    CHECK(errors == 1);
}

TEST_CASE("rain presets over the place's hours")
{
    Hours base = Flat(1.0f);
    base[5].fog = scene_data::Fog{{0.1f, 0.2f, 0.3f}, 1.0f};
    Hours rain = Flat(0.2f);
    for (auto &h : rain)
    {
        h.shadow_ao = 0.3f;
        h.fog = scene_data::Fog{{0.9f, 0.9f, 0.9f}, 7.0f};
        h.exposure = 5.0f;
    }
    const WeatherDay day = Weather({5, 6}, 1.0f, "rain_2");
    std::vector<std::string> asked;
    const auto find = [&](const std::string &name) -> const Hours * {
        asked.push_back(name);
        return name == "rain_2_sea" ? &rain : nullptr;
    };
    const HourTable sea = BuildHourTable(base, &day, true, true, find);
    CHECK(asked == std::vector<std::string>{"rain_2_sea", "rain_2_sea"});
    CHECK((sea.rain[5] && sea.rain[6] && !sea.rain[4]));
    CHECK((sea.hours[5].sun_intensity == 0.2f && sea.hours[5].shadow_ao == 0.3f && sea.hours[5].exposure == 1.0f));
    CHECK((sea.hours[5].fog->density == 7.0f && sea.hours[5].fog->color[0] == 0.1f));
    CHECK(sea.hours[6].fog->color[0] == 0.9f);
    CHECK(sea.hours[4].sun_intensity == 1.0f);
    const HourTable land = BuildHourTable(base, &day, false, true, find); // no "rain_2" preset
    CHECK((!land.rain[5] && land.hours[5].sun_intensity == 1.0f));
    const HourTable inside = BuildHourTable(base, &day, true, false, find);
    CHECK((!inside.rain[5] && inside.hours[5].sun_intensity == 1.0f));
    // A rain type without a sea variant lights the sea with its own preset.
    asked.clear();
    const WeatherDay storm = Weather({5}, 1.0f, "rain_4");
    const auto land_only = [&](const std::string &name) -> const Hours * {
        asked.push_back(name);
        return name == "rain_4" ? &rain : nullptr;
    };
    const HourTable stormy = BuildHourTable(base, &storm, true, true, land_only);
    CHECK(asked == std::vector<std::string>{"rain_4_sea", "rain_4"});
    CHECK((stormy.rain[5] && stormy.hours[5].sun_intensity == 0.2f));
}

TEST_CASE("a frame's state")
{
    scene_data::TimeOfDay tod = Day();
    tod.sun_height = 90.0f;
    HourTable table{Flat(0.5f), {}, Flat(0.5f)};
    Inputs in{tod};
    in.table = &table;

    in.hour = 13.0f;
    in.disc_sizes = {0.5f, 0.5f}; // the sun glow's sprites: not this sky's
    const State noon = Evaluate(in);
    CHECK((noon.light_is_sun && noon.light_dir.y == Approx(1.0f)));
    CHECK(noon.light_color.x == Approx(3.0f)); // the day period, not the hour table
    // Surfaces take it x10 / pi (the game's material pass), the sea as it is.
    CHECK(SurfaceLight(noon).x == Approx(3.0f * 10.0f / glm::pi<float>()));
    CHECK(noon.exposure == Approx(2.0f));
    CHECK(noon.shadow_strength == Approx(1.0f));
    // The sky's own: the period's radiances as given, the sun's light on its disc, Caribbean Legend's disc sizes.
    CHECK((noon.sky_day == glm::vec3(1.0f) && noon.sky_night == glm::vec3(0.01f, 0.02f, 0.03f)));
    CHECK((noon.sun_light.x == Approx(3.0f) && noon.moon_light == glm::vec3(0.0f)));
    CHECK((noon.sun_size == 0.12f && noon.moon_size == 0.104f && !noon.fog_from_horizon));
    // Exposure blends in log2: half way from sunset's 1 to the night's 4 is 2.
    in.hour = 20.0f;
    CHECK(Evaluate(in).exposure == Approx(2.0f));
    in.hour = 2.0f;
    const State night = Evaluate(in);
    CHECK((!night.light_is_sun && night.light_dir.y > 0.0f));
    CHECK((noon.light_shadows && night.light_shadows)); // the moon casts by night
    CHECK(night.light_color.z == Approx(0.1f));         // the night period's moon
    CHECK(night.light_color.x == Approx(0.02f));
    CHECK((night.moon_light.z == Approx(0.1f) && night.sun_light == glm::vec3(0.0f)));
    CHECK(night.exposure == Approx(4.0f));
    // Outdoors the periods' fill multiplies the drawn sky's light; nothing is added apart from it.
    CHECK((noon.sky_fill == glm::vec3(1.0f) && noon.ambient == glm::vec3(0.0f) && noon.fill_intensity == 1.0f));
    CHECK(noon.ground_fill == glm::vec3(0.0f)); // the periods' ground intensity is 0
    // The drawn sky's mean above, tinted, times the fill onto upward faces; onto downward ones only the ground's
    // bounce by the luminance of the light above: the game's irradiance cube is filtered from a sky pass that leaves
    // the lower hemisphere black.
    State lit = noon;
    lit.sky_tint = {1.0f, 0.5f, 1.0f};
    lit.ground_fill = glm::vec3(0.5f);
    ResolveSkyFill(lit, glm::vec3(0.2f), glm::vec3(0.15f));
    CHECK((lit.sky_light.x == Approx(0.2f) && lit.sky_light.y == Approx(0.1f) && lit.ambient == glm::vec3(0.0f)));
    const float ground = 0.5f * glm::dot(glm::vec3(0.2f, 0.1f, 0.2f), glm::vec3(0.2126f, 0.7152f, 0.0722f));
    CHECK(lit.ground.x == Approx(ground));
    CHECK(lit.ground.y == Approx(ground));
    // A face looking sideways sees the sky as a sideways face takes it, and half the ground.
    CHECK(lit.sky_by_direction);
    CHECK(lit.sky_side.y == Approx(0.075f));
    CHECK(SideAmbient(lit).x == Approx(0.15f + 0.5f * ground));

    CHECK(lit.sky_reflection == glm::vec3(1.0f)); // mirrored as the diffuse takes it
    // A game whose fill is the diffuse sky's alone: the ground bounces the untinted sky whatever the fill is, and a
    // surface mirrors the sky without the fill and the tint.
    State apart = noon;
    CHECK(!apart.fill_diffuse_sky_only);
    apart.fill_diffuse_sky_only = true;
    apart.sky_fill = {2.0f, 4.0f, 2.0f};
    apart.sky_tint = {1.0f, 0.5f, 1.0f};
    apart.ground_fill = glm::vec3(0.5f);
    ResolveSkyFill(apart, glm::vec3(0.2f), glm::vec3(0.15f));
    CHECK((apart.sky_light.x == Approx(0.4f) && apart.sky_light.y == Approx(0.4f)));
    CHECK((apart.ground.x == Approx(0.1f) && apart.ground.y == Approx(0.1f)));
    CHECK((apart.sky_reflection.x == Approx(0.5f) && apart.sky_reflection.y == Approx(0.5f)));
    in.shading.fill_diffuse_sky_only = true;
    in.shading.occlusion_ambient_only = true;
    CHECK((Evaluate(in).fill_diffuse_sky_only && Evaluate(in).occlusion_ambient_only));
    in.shading = {};

    // The period's camera: its exposure_ev on top of the base exposure, its grade kept for the post chain.
    scene_data::TimeOfDay graded = tod;
    graded.periods[scene_data::kDay].camera.type = "aces";
    graded.periods[scene_data::kDay].camera.exposure_ev = 1.0f;
    graded.periods[scene_data::kDay].camera.saturation = 1.2f;
    Inputs camera{graded};
    camera.table = &table;
    camera.hour = 13.0f;
    const State bright = Evaluate(camera);
    CHECK(bright.exposure == Approx(4.0f));
    CHECK((bright.grade && bright.grade->saturation == Approx(1.2f)));
    CHECK(!bright.grade->by_luminance);
    camera.shading.camera_by_luminance = true; // a game whose camera works on the luminance
    CHECK(Evaluate(camera).grade->by_luminance);

    // The shadows are as strong as the period's, not as the place's hours say, until an hour rains.
    scene_data::TimeOfDay soft = tod;
    soft.periods[scene_data::kDay].shadow_strength = 0.94f;
    HourTable shaded = table;
    for (auto &hour : shaded.hours)
        hour.shadow_ao = 0.3f;
    Inputs shadows{soft};
    shadows.table = &shaded;
    shadows.hour = 13.0f;
    CHECK(Evaluate(shadows).shadow_strength == Approx(0.94f));
    shaded.rain[13] = shaded.rain[14] = true;
    CHECK(Evaluate(shadows).shadow_strength == Approx(0.3f));

    // While an hour rains its preset keeps the light.
    table.rain[13] = table.rain[14] = true;
    in.hour = 13.0f;
    CHECK(Evaluate(in).light_color.x == Approx(0.5f));
    // The clouds and the discs take the rain's light too.
    CHECK(Evaluate(in).sun_light.x == Approx(0.5f));
    in.hour = 12.5f; // half way into the rain
    CHECK(Evaluate(in).light_color.x == Approx(1.75f));
    CHECK(Evaluate(in).sun_light.x == Approx(1.75f));
    table.rain[1] = table.rain[2] = true;
    in.hour = 2.0f; // the moon's light at night
    CHECK(Evaluate(in).moon_light.z == Approx(0.5f));
    table.rain = {};

    // Indoors only the hour table lights: its fill multiplies the clear sky of the hour, as outdoors.
    in.sky = false;
    in.inside = true;
    table.hours[13].exposure = 3.0f;
    in.hour = 13.0f;
    const State inside = Evaluate(in);
    CHECK((inside.light_color.x == Approx(0.5f) && inside.exposure == Approx(3.0f)));
    CHECK(inside.haze == 0.0f);
    const auto &fill = table.hours[13];
    CHECK((!inside.grade && inside.ambient == glm::vec3(0.0f) &&
           inside.sky_fill.x == Approx(fill.ambient_color[0] * fill.ambient_intensity) &&
           inside.sky_fill.z == Approx(fill.ambient_color[2] * fill.ambient_intensity) && inside.sky_fill.x > 0.0f));
    CHECK((!inside.sky && !inside.sky_drawn));
    // The sky is drawn round the interior (its windows and gun ports show it) as outdoors, and lights it no more for
    // it.
    in.sky_behind = true;
    const State port = Evaluate(in);
    in.sky = true;
    const State deck = Evaluate(in);
    in.sky = in.sky_behind = false;
    CHECK((!port.sky && port.sky_drawn && port.light_color == inside.light_color && port.sky_fill == inside.sky_fill));
    CHECK((port.sun_light == deck.sun_light && port.sun_light.x > 0.0f && port.sun_size == deck.sun_size));
    CHECK(
        (port.sky_day == deck.sky_day && port.haze == deck.haze && port.cloud_look.opacity == deck.cloud_look.opacity));
    // Indoors the game's own camera grades, its exposure_ev on the hour's.
    scene_data::ToneMapping aces;
    aces.type = "aces";
    aces.exposure_ev = -1.0f;
    aces.contrast = 0.7f;
    in.camera = &aces;
    const State cellar = Evaluate(in);
    CHECK((cellar.exposure == Approx(1.5f) && cellar.grade && cellar.grade->contrast == Approx(0.7f)));
    // The period's interior camera where the game's hours give one: its base exposure too.
    scene_data::TimeOfDay inner = tod;
    for (auto &p : inner.periods)
    {
        p.camera.type = "aces";
        p.camera.saturation = 0.8f;
        p.interior_camera.type = "aces";
        p.interior_camera.base_exposure = 2.0f;
        p.interior_camera.saturation = 1.2f;
    }
    Inputs room{inner, in.atmosphere, &aces, in.table};
    room.hour = in.hour;
    room.sky = false;
    room.inside = true;
    const State tavern = Evaluate(room);
    CHECK((tavern.exposure == Approx(6.0f) && tavern.grade && tavern.grade->saturation == Approx(1.2f)));
    // A jail: indoors for the camera, though the sky lights it. The same place outdoors keeps the period's own camera.
    room.sky = true;
    const State jail = Evaluate(room);
    CHECK((jail.exposure == Approx(6.0f) && jail.grade && jail.grade->saturation == Approx(1.2f)));
    room.inside = false;
    const State yard = Evaluate(room);
    CHECK((yard.light_color == jail.light_color && yard.exposure != Approx(6.0f)));
    CHECK((yard.grade && yard.grade->saturation == Approx(0.8f)));
    in.camera = nullptr;
}

TEST_CASE("the clouds' look of the hour")
{
    constexpr scene_data::TransitionHours kHours{5.0f, 6.0f, 7.0f, 9.0f, 17.0f, 18.0f, 19.0f, 20.0f};
    // Caribbean Legend's own periods by its own transition hours (5, 6, 7, 9, 17, 18, 19, 20).
    const auto &periods = EngineCloudPeriods();
    const CloudLook noon = EvaluateCloudLook(periods, MixPeriods(kHours, 12.0f));
    CHECK((noon.intensity == Approx(2.09f) && noon.opacity == Approx(0.28f) && noon.twilight == 0.0f));
    const CloudLook dusk = EvaluateCloudLook(periods, MixPeriods(kHours, 18.5f));
    CHECK((dusk.opacity == Approx(0.95f) && dusk.twilight == 1.0f));
    // Half way from the sunset to the night (smoothstep of 0.5): the twilight's share halves, the opacity rises to 1.
    const CloudLook late = EvaluateCloudLook(periods, MixPeriods(kHours, 19.5f));
    CHECK((late.twilight == Approx(0.5f) && late.opacity == Approx(0.975f) && late.ambient_intensity == Approx(0.54f)));
    const CloudLook night = EvaluateCloudLook(periods, MixPeriods(kHours, 2.0f));
    CHECK((night.intensity == Approx(0.35f) && night.twilight == 0.0f));
    // A game's periods come from its data, the layers' speeds in degrees per second.
    scene_data::TimeOfDay tod = Day();
    scene_data::Atmosphere atmosphere;
    scene_data::TexturedClouds &clouds = atmosphere.textured_clouds.emplace();
    clouds.enabled = true;
    clouds.periods = periods;
    clouds.periods[scene_data::kDay].opacity = 0.5f;
    clouds.rotation_speeds = {0.1f, 0.3f, 1.0f};
    clouds.layer_files[2] = {"rain.bmsky"};
    // The weather reads the layers' file names through it: the atmosphere's own, not a copy.
    CHECK(CloudFiles(&atmosphere) == &clouds);
    Inputs in{tod};
    in.atmosphere = &atmosphere;
    in.hour = 13.0f;
    const State s = Evaluate(in);
    CHECK(s.cloud_look.opacity == Approx(0.5f));
    CHECK(s.cloud_spin[2] == Approx(0.06f * 1000.0f / 350.0f));
}

TEST_CASE("the drawn sky's grade of the hour")
{
    scene_data::TimeOfDay tod = Day();
    scene_data::Atmosphere atmosphere;
    Inputs in{tod};
    in.atmosphere = &atmosphere;
    in.hour = 13.0f;
    CHECK(!Evaluate(in).sky_look); // a game without one
    scene_data::SkyAppearance &look = atmosphere.sky_appearance.emplace();
    look.periods[scene_data::kDay].exposure_ev = -0.4f;
    look.periods[scene_data::kDay].solar_glow_strength = 9.0f;
    look.periods[scene_data::kSunset].saturation = 2.0f;
    look.periods[scene_data::kSunset].solar_glow_strength = 16.0f;
    look.periods[scene_data::kSunset].solar_glow_radius_deg = 3.0f;
    CHECK(!Evaluate(in).sky_look); // or with it off
    look.enabled = true;
    const State noon = Evaluate(in);
    REQUIRE(noon.sky_look);
    CHECK((noon.sky_look->exposure_ev == Approx(-0.4f) && noon.sky_look->glow == 0.0f)); // the glow: a low sun's only
    // Half way from the sunset to the night the glow is half as strong and as wide as the sunset's.
    in.hour = 0.5f * (tod.transition_hours[6] + tod.transition_hours[7]);
    const State late = Evaluate(in);
    CHECK((late.sky_look->saturation == Approx(1.5f) && late.sky_look->glow == Approx(8.0f) &&
           late.sky_look->glow_radius == Approx(3.0f)));
    in.sky = false;
    CHECK(!Evaluate(in).sky_look);
}

TEST_CASE("fog of the hour and of the height")
{
    const scene_data::TimeOfDay tod = Day();
    scene_data::Atmosphere atmosphere;
    atmosphere.height_fog = true;
    scene_data::HeightFogProfile land;
    land.enabled = true;
    land.transition_hours = {5, 7, 8, 10, 17, 18, 19, 21};
    for (auto &p : land.periods)
    {
        p.attenuation_distance = 1000.0f;
        p.base_height = 0.0f;
        p.maximum_height = 40.0f;
        p.max_opacity = 0.9f;
        p.start_distance = 10.0f;
        p.max_distance = 4000.0f;
        p.color = {0.2f, 0.4f, 0.6f};
        p.tint = {0.5f, 1, 1};
    }
    land.periods[size_t(scene_data::kDay)].sky_color = true;
    atmosphere.land = land;
    HourTable table{Flat(1.0f), {}, Flat(1.0f)};
    table.hours[12].fog = scene_data::Fog{{1.0f, 0.0f, 0.0f}, 3.0f};
    Inputs in{tod};
    in.table = &table;
    in.atmosphere = &atmosphere;
    in.hour = 12.0f;
    const State foggy = Evaluate(in);
    CHECK(foggy.fog_density == Approx(0.03f)); // per 100 m in the preset
    CHECK(foggy.fog_color.x == Approx(1.0f));
    in.hour = 15.0f;
    const State clear = Evaluate(in);
    CHECK(clear.fog_density == Approx(0.001f));
    CHECK((clear.fog_layer == Approx(40.0f) && clear.fog_max == Approx(0.9f)));
    CHECK((clear.fog_start == Approx(10.0f) && clear.fog_end == Approx(4000.0f)));
    // A period that takes the sky's light: the sky times its tint instead of its own colour.
    CHECK((clear.fog_color == glm::vec3(0.0f) && clear.fog_sky_tint == glm::vec3(0.5f, 1.0f, 1.0f)));
    in.hour = 23.0f; // a period of its own colour
    CHECK((Evaluate(in).fog_color.z == Approx(0.6f) && Evaluate(in).fog_sky_tint == glm::vec3(0.0f)));
    in.hour = 12.5f; // half the hour's fog, half the height fog
    CHECK(Evaluate(in).fog_density == Approx(0.0155f));
    in.sea = true; // no sea profile
    in.hour = 15.0f;
    CHECK(Evaluate(in).fog_density == 0.0f);

    // The haze band's shape: its height, edge and the elevation its sky colour is taken at.
    scene_data::HorizonHaze haze;
    haze.enabled = haze.sky_color = true;
    haze.intensity = 0.8f;
    haze.sky_width_degrees = 30.0f;
    haze.edge_fade = 0.5f;
    haze.sample_elevation_degrees = 2.0f;
    haze.transition_hours = {5, 7, 8, 10, 17, 18, 19, 21};
    for (auto &c : haze.colors)
        c = {{0.5f, 1.0f, 1.0f}, {}, 2.0f};
    atmosphere.horizon_haze = haze;
    const State hazy = Evaluate(in);
    CHECK((hazy.haze == Approx(0.8f) && hazy.haze_height == Approx(0.5f) && hazy.haze_edge == 0.5f &&
           hazy.haze_sample == Approx(glm::radians(2.0f)) && hazy.haze_from_sky && hazy.haze_color.x == Approx(1.0f)));
}

TEST_CASE("rain clouds and wetness")
{
    const scene_data::TimeOfDay tod = Day();
    Inputs in{tod};
    const WeatherDay day = Weather({10, 11}, 1.0f, "rain_1");
    in.weather = &day;
    in.hour = 9.5f; // the rain comes at 10
    CHECK(Evaluate(in).rain_clouds == Approx(0.5f));
    in.hour = 10.5f;
    CHECK(Evaluate(in).rain_clouds == 1.0f);
    in.hour = 12.25f; // it stopped at 12
    const State after = Evaluate(in);
    CHECK(after.rain_clouds == Approx(1.0f - 0.15625f)); // smoothstep of 0.25
    CHECK(after.wetness == Approx(1.0f - 0.25f / 3.0f));
    in.hour = 14.0f;
    CHECK(Evaluate(in).rain_clouds == 0.0f);
    in.hour = 8.0f;
    CHECK(Evaluate(in).rain_clouds == 0.0f);
    CHECK(Evaluate(in).clouds == Approx(0.5f)); // a fifth of the density
}

TEST_CASE("wetness over the hours")
{
    // A rain of 0.6 at 10 and 11; the scripts mark 9, the hour before, rainy without an intensity.
    const scene_data::TimeOfDay tod = Day();
    Inputs in{tod};
    WeatherDay day = Weather({10, 11}, 0.6f, "rain_1");
    day.hours[9].rain = true;
    in.weather = &day;
    const auto wet = [&](float hour) {
        in.hour = hour;
        return Evaluate(in).wetness;
    };
    CHECK(wet(8.5f) == 0.0f);
    CHECK(wet(9.5f) == Approx(0.3f)); // rising with the rain into the rainy hour
    CHECK(wet(10.2f) == Approx(0.6f));
    CHECK(wet(11.9f) == Approx(0.6f));
    // It stopped at 12: a third per hour from 0.6, dry at 13.8, not cut short at 12.6.
    CHECK(wet(12.0f) == Approx(0.6f));
    CHECK(wet(13.0f) == Approx(0.6f - 1.0f / 3.0f));
    CHECK(wet(13.7f) == Approx(0.6f - 1.7f / 3.0f));
    CHECK(wet(13.9f) == 0.0f);
    CHECK(wet(20.0f) == 0.0f);

    // A game without hours: the rain thins out, the place stays as wet as it made it, then dries by the game's hours.
    RainWetness legacy;
    CHECK(legacy.Update(0.8f, 22.0f) == Approx(0.8f));
    CHECK(legacy.Update(0.1f, 22.1f) == Approx(0.8f - 0.1f / 3.0f));
    CHECK(legacy.Update(0.0f, 23.0f) == Approx(0.8f - 1.0f / 3.0f));
    CHECK(legacy.Update(0.0f, 0.2f) == Approx(0.8f - 2.2f / 3.0f)); // across midnight
    CHECK(legacy.Update(0.0f, 2.5f) == 0.0f);
    CHECK(legacy.Update(0.5f, 2.5f) == Approx(0.5f));
}

TEST_CASE("a lightning's flash")
{
    // A tenth into its pulse it is half lit: half way to 0.5 by day, to 40 at night; over, nothing.
    using Source = LightningFlash::Source;
    LightningFlash day;
    day.Start(0.25f, 1, Source::Message);
    CHECK(day.Advance(0.0125f, 12.0f) == Approx(0.75f));
    day.Start(1.0f, 1, Source::Message); // a flash runs: no new one
    CHECK(day.Advance(0.25f, 12.0f) == 1.0f);
    // A bolt of the lightning entity leaves the day alone and lights the night.
    LightningFlash bolt;
    bolt.Start(0.25f, 1, Source::Bolt);
    CHECK(bolt.Advance(0.0125f, 12.0f) == 1.0f);
    CHECK(bolt.Advance(0.0f, 22.0f) == Approx(20.5f));
    LightningFlash night;
    night.Start(0.25f, 2, Source::Message);
    CHECK(night.Advance(0.0f, 22.0f) == 1.0f);
    CHECK(night.Advance(0.1250f + 0.00625f, 22.0f) == Approx(20.5f)); // the second pulse
    State lit;
    lit.sky_day = glm::vec3(2.0f);
    lit.fill_intensity = 1.0f;
    ApplyFlash(lit, 0.5f);
    CHECK((lit.sky_day == glm::vec3(1.0f) && lit.fill_intensity == 0.5f && lit.sky_fill == glm::vec3(0.0f)));
}

TEST_CASE("every preset of an installed game for every hour", "[.corpus]")
{
    namespace fs = std::filesystem;
    const char *root = std::getenv("STORM_GAME_DIR");
    const fs::path ini = root ? fs::path(root) / "Resource" / "INI" : fs::path();
    if (!root || !*root || !fs::exists(ini / "time_of_day.json"))
    {
        std::puts("NOT_RUN: set STORM_GAME_DIR to an installed game with Resource/INI/time_of_day.json");
        std::exit(77);
    }
    scene_data::Report report;
    const scene_data::TimeOfDay tod = scene_data::ParseTimeOfDay(ReadFile(ini / "time_of_day.json"), report);
    const scene_data::Atmosphere atmosphere = scene_data::ParseAtmosphere(ReadFile(ini / "atmosphere.json"), report);
    REQUIRE(report.ok());
    std::map<std::string, Hours> rain;
    std::vector<std::pair<std::string, Hours>> places;
    for (const char *folder : {"Lighting", "weather"})
        for (const auto &entry : fs::directory_iterator(fs::path(root) / "Resource" / folder))
        {
            std::string extension = entry.path().extension().string();
            std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            if (!entry.is_regular_file() || extension != ".json")
                continue;
            scene_data::Report r;
            const scene_data::LightingPreset preset = scene_data::ParseLightingPreset(ReadFile(entry.path()), r);
            REQUIRE(r.ok());
            const std::optional<Hours> hours = CompleteHours(preset);
            INFO(entry.path().string());
            REQUIRE(hours);
            (preset.weather_type == "rain" ? rain[entry.path().stem().string()] : places.emplace_back().second) =
                *hours;
        }
    int states = 0;
    for (const auto &[name, hours] : places)
        for (const char *weather : {"0", "rain_1", "rain_4"})
        {
            const WeatherDay day = Weather({0, 5, 12, 23}, 1.0f, weather, 1.0f);
            for (const bool sea : {false, true})
            {
                const HourTable table = BuildHourTable(hours, &day, sea, true, [&](const std::string &n) {
                    return rain.contains(n) ? &rain.at(n) : nullptr;
                });
                for (const bool sky : {false, true})
                    for (float hour = 0.0f; hour < 24.0f; hour += 0.25f)
                    {
                        Inputs in{tod};
                        in.atmosphere = &atmosphere;
                        in.table = &table;
                        in.weather = &day;
                        in.sea = sea;
                        in.sky = sky;
                        in.hour = hour;
                        const State s = Evaluate(in);
                        INFO("hour " << hour << " sea " << sea << " sky " << sky);
                        REQUIRE((Finite(s.light_color) && Finite(s.ambient) && Finite(s.fog_color) &&
                                 Finite(s.light_dir) && Finite(s.haze_color) && Finite(s.sky_day)));
                        REQUIRE((std::isfinite(s.fog_density) && s.fog_density >= 0.0f && s.exposure > 0.0f &&
                                 std::isfinite(s.exposure)));
                        ++states;
                    }
            }
        }
    std::printf("%zu place presets, %zu rain presets, %d states\n", places.size(), rain.size(), states);
}

TEST_CASE("a time of day that is not enabled: the place's hours light the scene")
{
    scene_data::TimeOfDay tod = Day();
    tod.enabled = false;
    HourTable table;
    table.hours = Flat(0.5f);
    for (auto &hour : table.hours)
        hour.cloud_cover = 0.3f;
    table.hours[13].cloud_cover = 0.7f;
    Inputs in{tod};
    in.table = &table;
    in.hour = 12.5f;
    in.disc_sizes = {0.11f, 0.03f};
    const State noon = Evaluate(in);
    CHECK((noon.light_color == glm::vec3(0.5f) && SurfaceLight(noon) == noon.light_color));
    CHECK(noon.ambient.r == Approx(0.5f * 0.154f));
    CHECK((noon.legacy_materials && noon.exposure == 1.0f && !noon.grade && noon.sky_fill == glm::vec3(0.0f)));
    // The sky is the periods': the sun's own light on its disc and the clouds, on the one arc.
    CHECK((noon.sun_light == glm::vec3(3.0f) && noon.moon_light == glm::vec3(0.0f) && noon.sun_dir.y > 0.5f));
    // The discs of the sizes the scripts give the sun glow's sprites.
    CHECK((noon.light_is_sun && noon.sun_size == 0.11f && noon.moon_size == 0.03f && noon.sky_day == glm::vec3(1.0f)));
    // Its hours' fog colours were made for painted skies: outdoors the fog takes the drawn sky's horizon.
    CHECK(noon.fog_from_horizon);
    CHECK(noon.clouds == Approx(0.5f)); // the hours' cover, between 12 and 13
    in.hour = 0.5f;
    const State night = Evaluate(in);
    CHECK((night.moon_dir.y > 0.0f && !night.light_is_sun && night.light_dir == night.moon_dir));
    CHECK((night.light_color == glm::vec3(0.5f) && night.sun_light == glm::vec3(0.0f) && night.moon_light.b > 0.0f));
    // The sea's glare takes the periods' sun or moon, seen at the periods' exposure over the hour's; indoors and in a
    // game lit by its periods the direct light.
    for (auto &period : tod.periods)
    {
        period.base_exposure = 2.0f;
        period.camera.exposure_ev = 1.0f;
    }
    in.hour = 12.5f;
    const State glare = Evaluate(in);
    CHECK((glare.water_light == glare.sun_light * 4.0f && glare.light_color == glm::vec3(0.5f)));
    in.hour = 0.5f;
    // The moon at the light the glare was made for (0.1), five times the night's 0.02 here.
    tod.periods[scene_data::kNight].light_intensity = 0.02f;
    const State moon = Evaluate(in);
    CHECK((moon.water_light.b == Approx(moon.moon_light.b * 20.0f) && moon.water_light.b > 0.0f));
    tod.periods[scene_data::kNight].light_intensity = 0.1f;
    in.sky = false;
    CHECK(Evaluate(in).water_light == Evaluate(in).light_color);
    in.sky = true;
    tod.enabled = true;
    const State periods = Evaluate(in);
    CHECK(periods.water_light == periods.light_color);
    tod.enabled = false;

    // A rain as it falls lays its preset over the hour by its strength, a storm's over that by its share.
    Hours rain = Flat(0.1f), storm = Flat(0.02f);
    for (auto &hour : rain)
    {
        hour.shadow_ao = 0.0f;
        hour.fog = scene_data::Fog{{0.2f, 0.2f, 0.2f}, 0.4f};
    }
    RainNow falling{0.5f, 0.0f, &rain, &storm};
    in.rain_now = &falling;
    in.hour = 12.0f;
    const State showers = Evaluate(in);
    CHECK((showers.light_color.r == Approx(0.3f) && showers.shadow_strength == Approx(0.5f)));
    CHECK((showers.rain == 0.5f && showers.rain_clouds == 0.5f && showers.overcast == 0.5f));
    CHECK(showers.fog_density == Approx(0.2f * 0.01f));
    falling = {1.0f, 1.0f, &rain, &storm};
    const State gale = Evaluate(in);
    CHECK((gale.light_color.r == Approx(0.02f) && gale.rain_clouds == 1.0f && gale.DiscShown() == 0.0f));
    falling = {1.0f, 0.0f, nullptr, nullptr}; // no preset of that name: the place's light, the rain still falls
    CHECK((Evaluate(in).light_color.r == Approx(0.5f) && Evaluate(in).rain == 1.0f));
}

TEST_CASE("a game lit by its hours: the periods follow its sun")
{
    using scene_data::kDawn, scene_data::kDay, scene_data::kNight, scene_data::kSunset;
    // The sun's elevation: day from kDayAbove degrees, the twilight alone on the horizon, night from kNightBelow.
    const auto sine = [](float degrees) { return std::sin(glm::radians(degrees)); };
    const PeriodMix high = SunPeriods(sine(30.0f), false), low = SunPeriods(sine(6.0f), false);
    CHECK((high.to == kDay && high.t == 1.0f));
    CHECK((low.from == kSunset && low.to == kDay && low.t == Approx(0.5f)));
    CHECK(SunPeriods(0.0f, false).t == 0.0f);
    CHECK(SunPeriods(0.0f, true).from == kDawn);
    const PeriodMix under = SunPeriods(sine(-3.0f), false), down = SunPeriods(sine(-20.0f), true);
    CHECK((under.from == kNight && under.to == kSunset && under.t == Approx(0.5f)));
    CHECK((down.from == kNight && down.t == 0.0f));

    // In Evaluate: the sky's sun stands 24 degrees up at 18:00 on an arc of 72 degrees at noon. The clock's transition
    // hours would put that hour into the sunset; the sky, the clouds and the sea's periods are the day's.
    scene_data::TimeOfDay tod = Day();
    tod.enabled = false;
    tod.sun_height = 72.0f;
    HourTable table;
    table.hours = Flat(0.5f);
    Inputs in{tod};
    in.table = &table;
    in.sky = true;
    in.hour = 18.0f;
    const State evening = Evaluate(in);
    CHECK(std::asin(evening.sun_dir.y) > glm::radians(20.0f));
    CHECK(evening.periods == std::array<float, 4>{0.0f, 1.0f, 0.0f, 0.0f});
    CHECK((evening.sun_light == glm::vec3(3.0f) && evening.cloud_look.twilight == 0.0f));
    CHECK(evening.water_light == evening.sun_light * 2.0f); // the day's exposure 2, the hour's 1
    in.hour = 20.0f;                                        // on the horizon
    CHECK(Evaluate(in).periods[kSunset] == Approx(1.0f));
    in.hour = 6.0f;
    CHECK(Evaluate(in).periods[kDawn] == Approx(1.0f));
    in.hour = 21.0f;
    const State night = Evaluate(in);
    CHECK((night.periods[kNight] == 1.0f && night.cloud_look.intensity == Approx(0.35f)));
    // A game lit by its periods keeps the clock: 18:00 is its sunset.
    tod.enabled = true;
    in.hour = 18.0f;
    CHECK(Evaluate(in).periods[kSunset] == Approx(1.0f));
}

TEST_CASE("the engine's own environment data")
{
    namespace fs = std::filesystem;
    const fs::path root = STORM_ENGINE_ENVIRONMENT;
    scene_data::Report report;
    const scene_data::TimeOfDay tod = scene_data::ParseTimeOfDay(ReadFile(root / "ini/time_of_day.json"), report);
    const scene_data::Atmosphere atmosphere =
        scene_data::ParseAtmosphere(ReadFile(root / "ini/atmosphere.json"), report);
    for (const std::string &error : report.errors)
        UNSCOPED_INFO(error);
    CHECK(report.errors.empty());
    CHECK(report.unknown_keys.empty());
    CHECK(!tod.enabled);             // the places' hours light the scene
    CHECK(!CloudFiles(&atmosphere)); // the sky generates its layers
    CHECK(atmosphere.light_shafts);  // the shafts of a game whose data has none (environment_data.cpp)
    // The periods by the sun of the sky drawn: what per-period data (the sea's look) blends with. At 18:00 the sun
    // still stands some 24 degrees up: day; the sunset where it touches the horizon at 20:00.
    const auto shares = [&](float hour) {
        Inputs in{tod};
        in.sky = true;
        in.hour = hour;
        return Evaluate(in).periods;
    };
    CHECK(shares(12.0f) == std::array<float, 4>{0.0f, 1.0f, 0.0f, 0.0f});
    CHECK(shares(1.0f) == std::array<float, 4>{0.0f, 0.0f, 0.0f, 1.0f});
    CHECK(shares(18.0f) == std::array<float, 4>{0.0f, 1.0f, 0.0f, 0.0f});
    CHECK(shares(20.0f)[scene_data::kSunset] == Approx(1.0f));
    const std::array<float, 4> dusk = shares(19.5f);
    CHECK((dusk[1] > 0.0f && dusk[2] > 0.0f && dusk[1] + dusk[2] == Approx(1.0f)));
    std::map<std::string, Hours> places, rain;
    for (const char *folder : {"lighting", "weather"})
        for (const auto &entry : fs::directory_iterator(root / folder))
        {
            scene_data::Report preset_report;
            const scene_data::LightingPreset preset =
                scene_data::ParseLightingPreset(ReadFile(entry.path()), preset_report);
            INFO(entry.path().string());
            CHECK(preset_report.errors.empty());
            CHECK(preset_report.unknown_keys.empty());
            const std::optional<Hours> hours = CompleteHours(preset);
            REQUIRE(hours);
            for (const auto &hour : preset.hours)
                CHECK((hour && (preset.weather_type == "rain" || hour->cloud_cover)));
            (preset.weather_type == "rain" ? rain[entry.path().stem().string()] : places[preset.preset_name]) = *hours;
        }
    for (const char *name : {"BasePresets", "Sea", "Underwater"})
        CHECK(places.contains(name));
    for (const char *name : {"rain", "storm"})
        CHECK(rain.contains(name));
    // Every quarter hour of every place, outdoors, at sea and in a storm, gives a finite light.
    for (const auto &[name, hours] : places)
    {
        HourTable table;
        table.hours = hours;
        for (const bool sea : {false, true})
            for (int q = 0; q < 96; ++q)
            {
                const RainNow falling{1.0f, q % 2 ? 1.0f : 0.0f, &rain.at("rain"), &rain.at("storm")};
                Inputs in{tod};
                in.atmosphere = &atmosphere;
                in.table = &table;
                in.rain_now = q % 3 ? &falling : nullptr;
                in.hour = float(q) / 4.0f;
                in.sea = sea;
                const State s = Evaluate(in);
                INFO(name << " " << in.hour);
                CHECK((Finite(s.light_color) && Finite(s.ambient) && Finite(s.fog_color) && Finite(s.sun_light)));
                CHECK((s.ambient.r > 0.0f && s.exposure > 0.0f && s.clouds >= 0.0f && s.clouds <= 1.0f));
            }
    }
}

TEST_CASE("the engine's changes to games' data are whole and lie on no other file")
{
    namespace fs = std::filesystem;
    int files = 0;
    for (const auto &entry : fs::recursive_directory_iterator(fs::path(STORM_ENGINE_ENVIRONMENT) / "games"))
        if (entry.is_regular_file())
        {
            INFO(entry.path().string());
            scene_data::Report report;
            CHECK_FALSE(scene_data::AdjustGameData("{}", ReadFile(entry.path()), report));
            CHECK(report.errors.empty());
            ++files;
        }
    CHECK(files > 0);
}

TEST_CASE("Caribbean Legend's night on land is brighter by the engine's changes, its other hours stay", "[.corpus]")
{
    namespace fs = std::filesystem;
    const char *root = std::getenv("STORM_GAME_DIR");
    const std::string game = root ? ReadFile(fs::path(root) / "Resource/INI/time_of_day.json") : std::string();
    scene_data::Report report;
    const std::optional<std::string> adjusted = scene_data::AdjustGameData(
        game, ReadFile(fs::path(STORM_ENGINE_ENVIRONMENT) / "games/caribbean_legend/ini/time_of_day.json"), report);
    for (const std::string &error : report.errors)
        UNSCOPED_INFO(error);
    REQUIRE(report.ok());
    // A new build of the game plays with its dark night until its file is compared with the changes and listed there.
    INFO("the night's changes do not name this build's time_of_day.json (game_file_sha256)");
    REQUIRE(adjusted);
    const scene_data::TimeOfDay before = scene_data::ParseTimeOfDay(game, report);
    const scene_data::TimeOfDay after = scene_data::ParseTimeOfDay(*adjusted, report);
    REQUIRE(report.ok());
    // the fill of the sky by day or by night, as the picture shows it
    const auto fill = [](const scene_data::TimeOfDay &tod, float hour, glm::vec3 State::*sky) {
        Inputs in{tod};
        in.sky = true;
        in.hour = hour;
        const State s = Evaluate(in);
        return s.sky_fill * (s.*sky) * s.exposure;
    };
    const glm::vec3 was = fill(before, 0.0f, &State::sky_night);
    const glm::vec3 now = fill(after, 0.0f, &State::sky_night);
    CHECK((now.r > 1.5f * was.r && now.g > 1.5f * was.g && now.b > 1.2f * was.b));
    for (const float hour : {7.5f, 12.0f, 18.0f, 19.0f})
        CHECK(fill(before, hour, &State::sky_day) == fill(after, hour, &State::sky_day));
}

TEST_CASE("the wind's gusts come only while it rains")
{
    WindGusts gusts(7);
    for (int i = 0; i < 600; ++i)
        CHECK(gusts.Advance(0.1f, false) == 1.0f);
    float peak = 1.0f, last = 1.0f;
    for (int i = 0; i < 1000; ++i) // 100 s of rain: one gust at least
        peak = std::max(peak, last = gusts.Advance(0.1f, true));
    CHECK((peak >= 1.3f && peak <= 1.5f));
    // The rain stops: the gust under way ends, then the gain stays 1.
    for (int i = 0; i < 400; ++i)
        last = gusts.Advance(0.1f, false);
    CHECK(last == 1.0f);
    // Where the sky generates its layers the wind drifts them: the base and rain layers along it, the upper one veered
    // and faster, the faster the stronger it blows; nothing turns. A game's cloud files turn by its rotation speeds.
    const scene_data::TimeOfDay tod = Day();
    Inputs in{tod};
    in.wind_speed = 10.0f;
    in.wind_dir = {1.0f, 0.0f};
    const State windy = Evaluate(in);
    CHECK(windy.cloud_drift[1].x == Approx(kCloudWindShare * 10.0f));
    CHECK(windy.cloud_drift[1].y == Approx(0.0f));
    CHECK(windy.cloud_drift[2].x == Approx(windy.cloud_drift[1].x));
    CHECK(glm::length(windy.cloud_drift[0]) == Approx(kUpperWindShare * glm::length(windy.cloud_drift[1])));
    CHECK(windy.cloud_drift[0].y > 0.1f * windy.cloud_drift[0].x); // another heading aloft
    CHECK(windy.cloud_spin[1] == 0.0f);
    in.wind_speed = 5.0f;
    CHECK(Evaluate(in).cloud_drift[1].x == Approx(0.5f * windy.cloud_drift[1].x));
    scene_data::Atmosphere atmosphere;
    atmosphere.textured_clouds.emplace();
    atmosphere.textured_clouds->enabled = true;
    atmosphere.textured_clouds->rotation_speeds = {0.1f, 0.3f, 1.0f};
    in.atmosphere = &atmosphere;
    CHECK(Evaluate(in).cloud_drift[1].x > 0.0f); // no files: still the wind's
    atmosphere.textured_clouds->layer_files[1] = {"cumulus.bmsky"};
    CHECK(Evaluate(in).cloud_spin[1] == Approx(0.3f * kCloudSpinPerSpeed));
    CHECK(Evaluate(in).cloud_drift[1].x == 0.0f);
}

TEST_CASE("the morning mist")
{
    const scene_data::TimeOfDay tod = Day();
    Inputs in{tod};
    in.wind_speed = 3.0f;
    const auto mist = [&](float hour) {
        in.hour = hour;
        return Evaluate(in).mist;
    };
    const float thick = mist(6.5f);
    CHECK(thick > 0.0f);
    CHECK((Evaluate(in).fog_grey > 0.0f && Evaluate(in).fog_grey < 1.0f));
    CHECK((mist(5.0f) > 0.0f && mist(5.0f) < thick && mist(8.5f) > 0.0f && mist(8.5f) < thick));
    for (const float hour : {0.0f, 4.5f, 9.5f, 12.0f, 19.0f, 23.9f})
        CHECK((mist(hour) == 0.0f && Evaluate(in).fog_grey == 0.0f));
    in.sea = true; // one looks farther over it
    CHECK((mist(6.5f) > 0.0f && mist(6.5f) < thick));
    in.sea = false;
    // The wind blows it away, the rain washes it down, and a room has none.
    in.wind_speed = 18.0f;
    CHECK((mist(6.5f) > 0.0f && mist(6.5f) < thick));
    in.wind_speed = 30.0f;
    CHECK(mist(6.5f) == 0.0f);
    in.wind_speed = 3.0f;
    const RainNow rain{.rain = 1.0f};
    in.rain_now = &rain;
    CHECK(mist(6.5f) == 0.0f);
    in.rain_now = nullptr;
    in.sky = false;
    CHECK(mist(6.5f) == 0.0f);
}
