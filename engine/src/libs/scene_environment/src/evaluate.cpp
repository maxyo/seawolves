#include "storm/environment/evaluate.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace storm::environment
{
namespace
{
using scene_data::LightingHour;
using scene_data::Rgb;
using scene_data::TimeOfDayPeriod;

// Where a place's hours light the scene (a time of day not enabled) an hour's fill multiplies this irradiance: a fill
// of 1, a clear noon's in the clouds' terms, is then the ambient of «Каждому своё»'s clear noons (its scripts' 95..105
// of 255, gamma-encoded). Elsewhere the fill multiplies the clear sky's (State::sky_fill).
constexpr float kPresetFillIrradiance = 0.154f;
// The share of the sky a game's own cloud files cover: a broken sky (their mean opacity, 0.15, is over thin edges too).
constexpr float kFileCloudCover = 0.3f;
// The generated layers' cover counts their solid parts; the thin ones round them, which shade too, are about so much
// more.
constexpr float kThinClouds = 0.18f;
// The wind the clouds' shadows move with at the least (m/s): a town's air may stand still, the clouds' does not.
constexpr float kLeastCloudWind = 5.0f;
// The morning mist (State::mist) at its thickest, over the land and over the open sea, where one looks much farther.
constexpr float kLandMist = 0.0038f, kSeaMist = 0.0011f;
constexpr float kMistGrey = 0.65f; // State::fog_grey at its thickest
// The wind (m/s) that begins to blow the mist away, and that leaves none.
constexpr float kMistWind = 12.0f, kNoMistWind = 26.0f;
// A game lit by its hours: its material pass's x10 on the sun's and moon's light over its diffuse term's pi
// (State::surface_scale).
constexpr float kSurfaceScale = 10.0f / glm::pi<float>();
// The moon's light (the periods' units, before the exposure) that the sea's glare was made for: a faint silver road
// under the moon. A game lit by its hours gives its night period a moon dim enough for its clouds and its scene; its
// sea's glare takes the moon at this light in that moon's colour (State::water_light).
constexpr float kWaterMoonLight = 0.1f;
// The half sizes of the sun's and the moon's sprites in Caribbean Legend's sky with its hours (its sky shader's own).
constexpr float kSunSize = 0.12f, kMoonSize = 0.104f;

glm::vec3 Vec(const Rgb &c)
{
    return {c[0], c[1], c[2]};
}

Rgb Mix(const Rgb &a, const Rgb &b, float t)
{
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}

float Mix(float a, float b, float t)
{
    return a + (b - a) * t;
}

float Smooth01(float x)
{
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

float Wrap24(float hour)
{
    const float h = std::fmod(std::fmod(hour, 24.0f) + 24.0f, 24.0f);
    return h < 24.0f ? h : 0.0f; // fmod of a value just below 0 can round up to 24
}

// Every field linear but the exposure, which blends in log2 (a day at twice the exposure of the night is half-way
// at the square root of two). The camera's grade blends field by field.
TimeOfDayPeriod Blend(const TimeOfDayPeriod &a, const TimeOfDayPeriod &b, float t)
{
    TimeOfDayPeriod p = a;
    p.light_color = Mix(a.light_color, b.light_color, t);
    p.light_intensity = Mix(a.light_intensity, b.light_intensity, t);
    p.shadow_strength = Mix(a.shadow_strength, b.shadow_strength, t);
    p.sky_day_radiance = Mix(a.sky_day_radiance, b.sky_day_radiance, t);
    p.sky_night_radiance = Mix(a.sky_night_radiance, b.sky_night_radiance, t);
    p.sky_fill_color = Mix(a.sky_fill_color, b.sky_fill_color, t);
    p.sky_fill_intensity = Mix(a.sky_fill_intensity, b.sky_fill_intensity, t);
    p.diffuse_sky_tint = Mix(a.diffuse_sky_tint, b.diffuse_sky_tint, t);
    p.ground_color = Mix(a.ground_color, b.ground_color, t);
    p.ground_intensity = Mix(a.ground_intensity, b.ground_intensity, t);
    p.base_exposure = std::exp2(Mix(std::log2(a.base_exposure), std::log2(b.base_exposure), t));
    p.camera.exposure_ev = Mix(a.camera.exposure_ev, b.camera.exposure_ev, t);
    p.camera.contrast = Mix(a.camera.contrast, b.camera.contrast, t);
    p.camera.saturation = Mix(a.camera.saturation, b.camera.saturation, t);
    p.camera.temperature = Mix(a.camera.temperature, b.camera.temperature, t);
    p.camera.tint = Mix(a.camera.tint, b.camera.tint, t);
    p.camera.color_filter = Mix(a.camera.color_filter, b.camera.color_filter, t);
    p.camera.lift = Mix(a.camera.lift, b.camera.lift, t);
    p.camera.gamma = Mix(a.camera.gamma, b.camera.gamma, t);
    p.camera.gain = Mix(a.camera.gain, b.camera.gain, t);
    const scene_data::ToneMapping &ia = a.interior_camera, &ib = b.interior_camera;
    p.interior_camera.base_exposure = std::exp2(Mix(std::log2(ia.base_exposure), std::log2(ib.base_exposure), t));
    p.interior_camera.exposure_ev = Mix(ia.exposure_ev, ib.exposure_ev, t);
    p.interior_camera.contrast = Mix(ia.contrast, ib.contrast, t);
    p.interior_camera.saturation = Mix(ia.saturation, ib.saturation, t);
    p.interior_camera.temperature = Mix(ia.temperature, ib.temperature, t);
    p.interior_camera.tint = Mix(ia.tint, ib.tint, t);
    p.interior_camera.color_filter = Mix(ia.color_filter, ib.color_filter, t);
    p.interior_camera.lift = Mix(ia.lift, ib.lift, t);
    p.interior_camera.gamma = Mix(ia.gamma, ib.gamma, t);
    p.interior_camera.gain = Mix(ia.gain, ib.gain, t);
    p.bloom_intensity = Mix(a.bloom_intensity, b.bloom_intensity, t);
    p.bloom_threshold = Mix(a.bloom_threshold, b.bloom_threshold, t);
    p.bloom_soft_threshold = Mix(a.bloom_soft_threshold, b.bloom_soft_threshold, t);
    p.emission = Mix(a.emission, b.emission, t);
    return p;
}

TimeOfDayPeriod PeriodAt(const scene_data::TimeOfDay &tod, const PeriodMix &m)
{
    return Blend(tod.periods[size_t(m.from)], tod.periods[size_t(m.to)], m.t);
}

// The sun or moon on an arc from `rise` to `set` (hours, across midnight too): above the horizon in between, below
// it for the rest of the day. The arc's plane leans by the noon elevation and turns by the azimuth.
glm::vec3 Arc(float hour, float rise, float set, float elevation, float azimuth)
{
    const float span = Wrap24(set - rise);
    const float x = Wrap24(hour - rise);
    const float t = x <= span ? x / span : 1.0f + (x - span) / (24.0f - span);
    const float theta = t * glm::pi<float>();
    const glm::vec3 d{std::cos(theta), std::sin(theta) * std::sin(elevation), std::sin(theta) * std::cos(elevation)};
    const float ca = std::cos(azimuth), sa = std::sin(azimuth);
    return {d.x * ca + d.z * sa, d.y, -d.x * sa + d.z * ca};
}

// Rec. 709 luminance of a linear colour.
float Luma(glm::vec3 c)
{
    return glm::dot(c, glm::vec3(0.2126f, 0.7152f, 0.0722f));
}

LightingHour MixHour(const LightingHour &a, const LightingHour &b, float t)
{
    LightingHour h = a;
    h.ambient_color = Mix(a.ambient_color, b.ambient_color, t);
    h.ambient_intensity = Mix(a.ambient_intensity, b.ambient_intensity, t);
    h.sun_color = Mix(a.sun_color, b.sun_color, t);
    h.sun_intensity = Mix(a.sun_intensity, b.sun_intensity, t);
    h.bloom_intensity = Mix(a.bloom_intensity, b.bloom_intensity, t);
    h.bloom_threshold = Mix(a.bloom_threshold, b.bloom_threshold, t);
    h.bloom_soft_threshold = Mix(a.bloom_soft_threshold, b.bloom_soft_threshold, t);
    h.emission = Mix(a.emission, b.emission, t);
    h.shadow_ao = Mix(a.shadow_ao, b.shadow_ao, t);
    if (a.fog || b.fog)
    {
        // An hour without fog counts as fog of no density in the other's colour.
        const scene_data::Fog fa = a.fog.value_or(scene_data::Fog{b.fog ? b.fog->color : Rgb{}, 0.0f});
        const scene_data::Fog fb = b.fog.value_or(scene_data::Fog{fa.color, 0.0f});
        h.fog = scene_data::Fog{Mix(fa.color, fb.color, t), Mix(fa.density, fb.density, t)};
    }
    if (a.cloud_cover || b.cloud_cover)
        h.cloud_cover = Mix(a.cloud_cover.value_or(0.0f), b.cloud_cover.value_or(0.0f), t);
    if (a.sea && b.sea)
    {
        h.sea->color = Mix(a.sea->color, b.sea->color, t);
        h.sea->sky_color = Mix(a.sea->sky_color, b.sea->sky_color, t);
        h.sea->params = Mix(a.sea->params, b.sea->params, t);
    }
    for (const auto &[group, light] : b.point_lights)
    {
        const scene_data::PointLightGroup from = a.point_lights.contains(group) ? a.point_lights.at(group) : light;
        h.point_lights[group] = {Mix(from.color, light.color, t), Mix(from.intensity, light.intensity, t)};
    }
    return h;
}

// `a` towards `b` by `t`; `b` itself from 1 on.
float Toward(float a, float b, float t)
{
    return t >= 1.0f ? b : Mix(a, b, t);
}

Rgb Toward(const Rgb &a, const Rgb &b, float t)
{
    return t >= 1.0f ? b : Mix(a, b, t);
}

// A rain preset's hour over a place's by `weight`: the sun, the ambient, the shadow and the fog's density (the place
// keeps its fog colour, the rain's where the place has none).
void LayRain(LightingHour &hour, const LightingHour &over, float weight)
{
    hour.sun_color = Toward(hour.sun_color, over.sun_color, weight);
    hour.sun_intensity = Toward(hour.sun_intensity, over.sun_intensity, weight);
    hour.ambient_color = Toward(hour.ambient_color, over.ambient_color, weight);
    hour.ambient_intensity = Toward(hour.ambient_intensity, over.ambient_intensity, weight);
    hour.shadow_ao = Toward(hour.shadow_ao, over.shadow_ao, weight);
    if (over.fog)
        hour.fog = scene_data::Fog{hour.fog ? hour.fog->color : over.fog->color,
                                   Toward(hour.fog ? hour.fog->density : 0.0f, over.fog->density, weight)};
}

scene_data::CloudPeriod BlendClouds(const scene_data::CloudPeriod &a, const scene_data::CloudPeriod &b, float t)
{
    scene_data::CloudPeriod p;
    const auto mix = [t](float x, float y) { return Mix(x, y, t); };
    p.intensity = mix(a.intensity, b.intensity);
    p.opacity = mix(a.opacity, b.opacity);
    p.edge_lighting_strength = mix(a.edge_lighting_strength, b.edge_lighting_strength);
    p.reflection_strength = mix(a.reflection_strength, b.reflection_strength);
    p.moon_intensity = mix(a.moon_intensity, b.moon_intensity);
    p.sun_transmission_strength = mix(a.sun_transmission_strength, b.sun_transmission_strength);
    p.moon_transmission_strength = mix(a.moon_transmission_strength, b.moon_transmission_strength);
    p.sun_transmission_radius = mix(a.sun_transmission_radius, b.sun_transmission_radius);
    p.moon_transmission_radius = mix(a.moon_transmission_radius, b.moon_transmission_radius);
    p.sun_intensity = mix(a.sun_intensity, b.sun_intensity);
    p.ambient_intensity = mix(a.ambient_intensity, b.ambient_intensity);
    p.sky_tint = mix(a.sky_tint, b.sky_tint);
    p.lighting_contrast = mix(a.lighting_contrast, b.lighting_contrast);
    p.twilight_sun_multiplier = mix(a.twilight_sun_multiplier, b.twilight_sun_multiplier);
    p.twilight_base_lighting = mix(a.twilight_base_lighting, b.twilight_base_lighting);
    p.twilight_warmth = mix(a.twilight_warmth, b.twilight_warmth);
    p.twilight_edge_color = mix(a.twilight_edge_color, b.twilight_edge_color);
    p.twilight_opposite_strength = mix(a.twilight_opposite_strength, b.twilight_opposite_strength);
    p.twilight_transition_width = mix(a.twilight_transition_width, b.twilight_transition_width);
    p.twilight_ambient_intensity = mix(a.twilight_ambient_intensity, b.twilight_ambient_intensity);
    p.twilight_tint = Mix(a.twilight_tint, b.twilight_tint, t);
    return p;
}
} // namespace

PeriodMix MixPeriods(const scene_data::TransitionHours &hours, float hour)
{
    const float h = Wrap24(hour);
    int previous = scene_data::kNight;
    for (int i = 0; i < scene_data::kPeriods; ++i)
    {
        const float begin = hours[size_t(2 * i)], end = hours[size_t(2 * i + 1)];
        if (!(h >= begin))
            return {previous, previous, 0.0f};
        if (h < end)
            return {previous, i, Smooth01((h - begin) / std::max(end - begin, 1e-3f))};
        previous = i;
    }
    return {scene_data::kNight, scene_data::kNight, 0.0f};
}

PeriodMix SunPeriods(float elevation, bool morning)
{
    const float degrees = glm::degrees(std::asin(std::clamp(elevation, -1.0f, 1.0f)));
    const int twilight = morning ? scene_data::kDawn : scene_data::kSunset;
    if (degrees >= 0.0f)
        return {twilight, scene_data::kDay, Smooth01(degrees / kDayAbove)};
    return {scene_data::kNight, twilight, Smooth01(1.0f - degrees / kNightBelow)};
}

Celestial EvaluateCelestial(const scene_data::CelestialTimes &times, float hour, SkyArc sun, SkyArc moon)
{
    const float h = Wrap24(hour);
    const auto on_arc = [h](float rise, float set, const SkyArc &arc) {
        return Arc(h, rise, set, glm::radians(std::isnan(arc.height) ? 60.0f : std::clamp(arc.height, 1.0f, 179.0f)),
                   glm::radians(std::isnan(arc.azimuth) ? 0.0f : arc.azimuth));
    };
    Celestial c;
    c.sun_dir = on_arc(kSunriseHour, kSunsetHour, sun);
    c.moon_dir = on_arc(kSunsetHour - times.moon_overlap_hours, kSunriseHour + times.moon_overlap_hours, moon);
    const float handoff = times.handoff_hours, dusk = times.twilight_hours;
    c.sun_weight = Smooth01((h - kSunriseHour) / handoff) * (1.0f - Smooth01((h - (kSunsetHour - handoff)) / handoff));
    c.twilight = Smooth01((h - (kSunriseHour - dusk)) / (2.0f * dusk)) *
                 (1.0f - Smooth01((h - (kSunsetHour - dusk)) / (2.0f * dusk)));
    c.moon_shadows = h < times.shadow_morning_hour || h >= times.shadow_evening_hour;
    // Around the hours the shadows pass between the moon and the sun they fade out and in over the fade's minutes.
    const auto fade = [&](float at, float minutes) {
        return minutes > 0.0f ? Smooth01(std::fabs(h - at) * 120.0f / minutes) : 1.0f;
    };
    c.shadow_fade = std::min(fade(times.shadow_evening_hour, times.shadow_evening_fade_minutes),
                             fade(times.shadow_morning_hour, times.shadow_morning_fade_minutes));
    return c;
}

const scene_data::TexturedClouds *CloudFiles(const scene_data::Atmosphere *atmosphere)
{
    if (!atmosphere || !atmosphere->textured_clouds)
        return nullptr;
    const scene_data::TexturedClouds &clouds = *atmosphere->textured_clouds;
    if (!clouds.enabled || std::ranges::all_of(clouds.layer_files, [](const auto &f) { return f.empty(); }))
        return nullptr;
    return &clouds;
}

std::array<glm::vec2, 3> WindCloudDrift(glm::vec2 dir, float speed)
{
    const float length = glm::length(dir);
    if (length <= 0.0f || speed <= 0.0f)
        return {};
    const glm::vec2 low = dir / length * (kCloudWindShare * speed);
    const float veer = glm::radians(kUpperVeer), c = std::cos(veer), s = std::sin(veer);
    const glm::vec2 upper = glm::vec2(c * low.x - s * low.y, s * low.x + c * low.y) * kUpperWindShare;
    return {upper, low, low};
}

float RainWetness::Update(float rain, float hour)
{
    const float passed = hour_ < 0.0f ? 0.0f : std::fmod(hour - hour_ + 24.0f, 24.0f);
    hour_ = hour;
    level_ = std::max(rain, WetnessAfter(level_, passed));
    return level_;
}

const std::array<scene_data::CloudPeriod, scene_data::kPeriods> &EngineCloudPeriods()
{
    // The game's built-in cloud periods: one look for every period but the intensity, opacity, sunlight and
    // ambient of dawn, sunset and night.
    static const std::array<scene_data::CloudPeriod, scene_data::kPeriods> periods = [] {
        scene_data::CloudPeriod day;
        day.intensity = 2.09f;
        day.opacity = 0.28f;
        day.edge_lighting_strength = 0.96f;
        day.reflection_strength = 0.24f;
        day.moon_intensity = 1.0f;
        day.sun_transmission_strength = 1.96f;
        day.moon_transmission_strength = 5.13f;
        day.sun_transmission_radius = 19.1f;
        day.moon_transmission_radius = 15.1f;
        day.sun_intensity = 1.05f;
        day.ambient_intensity = 3.22f;
        day.sky_tint = 0.63f;
        day.lighting_contrast = 1.59f;
        day.twilight_sun_multiplier = 0.98f;
        day.twilight_base_lighting = 2.12f;
        day.twilight_warmth = 1.0f;
        day.twilight_edge_color = 0.22f;
        day.twilight_opposite_strength = 0.76f;
        day.twilight_transition_width = 130.9f;
        day.twilight_ambient_intensity = 1.42f;
        day.twilight_tint = {0.4196f, 0.5098f, 0.6824f};
        std::array<scene_data::CloudPeriod, scene_data::kPeriods> p{day, day, day, day};
        for (const int twilight : {scene_data::kDawn, scene_data::kSunset})
        {
            p[size_t(twilight)].intensity = 2.1f;
            p[size_t(twilight)].opacity = 0.95f;
            p[size_t(twilight)].sun_intensity = 1.0f;
            p[size_t(twilight)].ambient_intensity = 1.0f;
        }
        p[scene_data::kNight].intensity = 0.35f;
        p[scene_data::kNight].opacity = 1.0f;
        p[scene_data::kNight].ambient_intensity = 0.08f;
        return p;
    }();
    return periods;
}

CloudLook EvaluateCloudLook(const std::array<scene_data::CloudPeriod, scene_data::kPeriods> &periods,
                            const PeriodMix &m)
{
    const scene_data::CloudPeriod p = BlendClouds(periods[size_t(m.from)], periods[size_t(m.to)], m.t);
    const auto twilight = [](int period) { return period == scene_data::kDawn || period == scene_data::kSunset; };
    CloudLook look;
    look.intensity = p.intensity;
    look.opacity = p.opacity;
    look.edge = p.edge_lighting_strength;
    look.twilight = (twilight(m.from) ? 1.0f - m.t : 0.0f) + (twilight(m.to) ? m.t : 0.0f);
    look.sun_transmission = p.sun_transmission_strength;
    look.moon_transmission = p.moon_transmission_strength;
    look.sun_radius = p.sun_transmission_radius;
    look.moon_radius = p.moon_transmission_radius;
    look.sun_intensity = p.sun_intensity;
    look.ambient_intensity = p.ambient_intensity;
    look.sky_tint = p.sky_tint;
    look.contrast = p.lighting_contrast;
    look.twilight_sun = p.twilight_sun_multiplier;
    look.twilight_base = p.twilight_base_lighting;
    look.twilight_warmth = p.twilight_warmth;
    look.twilight_edge = p.twilight_edge_color;
    look.twilight_opposite = p.twilight_opposite_strength;
    look.twilight_width = p.twilight_transition_width;
    look.twilight_ambient = p.twilight_ambient_intensity;
    look.twilight_tint = Vec(p.twilight_tint);
    look.moon_intensity = p.moon_intensity;
    return look;
}

namespace
{
SkyLook EvaluateSkyLook(const scene_data::SkyAppearance &look, const PeriodMix &m)
{
    const scene_data::SkyAppearancePeriod &a = look.periods[size_t(m.from)], &b = look.periods[size_t(m.to)];
    const auto color = [&](Rgb scene_data::SkyAppearancePeriod::*field) { return Vec(Mix(a.*field, b.*field, m.t)); };
    const auto number = [&](float scene_data::SkyAppearancePeriod::*field) { return Mix(a.*field, b.*field, m.t); };
    using Period = scene_data::SkyAppearancePeriod;
    SkyLook s;
    s.tint = color(&Period::tint);
    s.saturation = number(&Period::saturation);
    s.contrast = number(&Period::contrast);
    s.exposure_ev = number(&Period::exposure_ev);
    s.zenith = color(&Period::zenith_color);
    s.horizon = color(&Period::horizon_color);
    s.gradient = number(&Period::gradient_strength);
    s.gradient_height = number(&Period::gradient_height_deg);
    s.gradient_power = number(&Period::gradient_power);
    s.sunset = color(&Period::sunset_color);
    s.opposite = color(&Period::opposite_color);
    s.sunset_strength = number(&Period::sunset_strength);
    s.opposite_strength = number(&Period::opposite_strength);
    s.sunset_height = number(&Period::sunset_height_deg);
    s.sunset_width = number(&Period::sunset_width_deg);
    // The glow is a low sun's: the dawn's and the sunset's alone, its radius theirs by their glow's strength.
    const auto glow = [](const Period &p, int period) {
        return period == scene_data::kDawn || period == scene_data::kSunset ? p.solar_glow_strength : 0.0f;
    };
    const float from = glow(a, m.from) * (1.0f - m.t), to = glow(b, m.to) * m.t;
    s.glow = from + to;
    if (s.glow > 0.0f)
        s.glow_radius = (from * a.solar_glow_radius_deg + to * b.solar_glow_radius_deg) / s.glow;
    return s;
}
} // namespace

std::optional<CameraGrade> Grade(const scene_data::ToneMapping &camera, const ShadingModel &shading)
{
    if (camera.type != "aces")
        return std::nullopt;
    CameraGrade g;
    g.by_luminance = shading.camera_by_luminance;
    g.contrast = camera.contrast;
    g.saturation = camera.saturation;
    g.temperature = camera.temperature;
    g.tint = camera.tint;
    g.color_filter = Vec(camera.color_filter);
    g.lift = Vec(camera.lift);
    g.gamma = Vec(camera.gamma);
    g.gain = Vec(camera.gain);
    return g;
}

std::optional<Hours> CompleteHours(const scene_data::LightingPreset &preset)
{
    std::array<int, 24> present{};
    int count = 0;
    for (int h = 0; h < 24; ++h)
        if (preset.hours[size_t(h)])
            present[size_t(count++)] = h;
    if (count == 0)
        return std::nullopt;
    Hours out;
    for (int h = 0; h < 24; ++h)
    {
        if (preset.hours[size_t(h)])
        {
            out[size_t(h)] = *preset.hours[size_t(h)];
            continue;
        }
        // The nearest present hours before and after on the 24-hour circle.
        int before = present[size_t(count - 1)], after = present[0];
        for (int i = 0; i < count; ++i)
            if (present[size_t(i)] < h)
                before = present[size_t(i)];
        for (int i = count - 1; i >= 0; --i)
            if (present[size_t(i)] > h)
                after = present[size_t(i)];
        const int gap = (after - before + 24) % 24;
        const float t = gap == 0 ? 0.0f : float((h - before + 24) % 24) / float(gap);
        LightingHour mixed = MixHour(*preset.hours[size_t(before)], *preset.hours[size_t(after)], t);
        // Not interpolated: the exposure, the image-based light (the last one the file gave before this hour) and the
        // world map's sea colours.
        mixed.exposure = LightingHour{}.exposure;
        mixed.hdr_texture.clear();
        mixed.night_texture.clear();
        for (int p = h - 1; p >= 0; --p)
            if (preset.hours[size_t(p)])
            {
                mixed.hdr_texture = preset.hours[size_t(p)]->hdr_texture;
                mixed.night_texture = preset.hours[size_t(p)]->night_texture;
                break;
            }
        if (mixed.sea)
            mixed.sea->deep_color.reset(), mixed.sea->shallow_color.reset();
        out[size_t(h)] = std::move(mixed);
    }
    return out;
}

WeatherDay ParseWeatherDay(std::span<const std::array<std::string, 16>, 25> rows, const WeatherFields &fields,
                           float pre_rain, const std::function<void(const std::string &)> &error)
{
    WeatherDay day;
    day.pre_rain = pre_rain;
    for (size_t h = 0; h < rows.size(); ++h)
    {
        const auto &row = rows[h];
        WeatherHour &out = day.hours[h];
        const auto number = [&](int field, float &value) {
            const std::string &text = row[size_t(field)];
            const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (ec != std::errc() || end != text.data() + text.size())
                error("hour " + std::to_string(h) + " field " + std::to_string(field) + ": not a number: '" + text +
                      "'");
        };
        const auto flag = [&](int field) {
            float value = 0.0f;
            number(field, value);
            return value != 0.0f;
        };
        number(fields.cloud_density, out.cloud_density);
        number(fields.rain_intensity, out.rain_intensity);
        out.rain = flag(fields.rain);
        out.storm = flag(fields.storm);
        out.tornado = flag(fields.tornado);
        out.lightning = flag(fields.lightning);
        out.rainbow = flag(fields.rainbow);
        const std::string &preset = row[size_t(fields.preset)];
        float none = 0.0f;
        if (const auto [end, ec] = std::from_chars(preset.data(), preset.data() + preset.size(), none);
            ec != std::errc() || end != preset.data() + preset.size())
            out.preset = preset;
    }
    for (size_t h = 0; h < 24; ++h)
        if (!day.hours[h].rain)
            day.hours[h].post_rain = h == 0 ? pre_rain : day.hours[h - 1].rain_intensity;
    return day;
}

HourTable BuildHourTable(const Hours &base, const WeatherDay *weather, bool sea, bool rain_allowed,
                         const std::function<const Hours *(const std::string &)> &rain_preset)
{
    HourTable table;
    table.hours = base;
    table.clear = base;
    if (!weather || !rain_allowed)
        return table;
    for (size_t h = 0; h < 24; ++h)
    {
        const std::string &name = weather->hours[h].preset;
        if (name.empty())
            continue;
        const Hours *rain = sea ? rain_preset(name + "_sea") : nullptr;
        if (!rain)
            rain = rain_preset(name);
        if (!rain)
            continue;
        LayRain(table.hours[h], (*rain)[h], 1.0f);
        table.rain[h] = true;
    }
    return table;
}

std::array<float, scene_data::kPeriods> PeriodShares(const PeriodMix &m)
{
    std::array<float, scene_data::kPeriods> shares{};
    shares[size_t(m.from)] += 1.0f - m.t;
    shares[size_t(m.to)] += m.t;
    return shares;
}

State Evaluate(const Inputs &in)
{
    State s;
    const float h = Wrap24(in.hour);
    const int h0 = std::min(int(h), 23), h1 = (h0 + 1) % 24;
    const float f = h - float(h0);
    s.hour = h;
    s.sky = in.sky;
    s.sky_drawn = in.sky || in.sky_behind;
    s.ambient_light = in.ambient_light;
    s.sea = in.sea;

    // The hour table: what the place's presets give between this hour and the next.
    glm::vec3 hour_sun{0.0f}, hour_fill{0.0f};
    float hour_fill_intensity = 0.0f;
    float hour_exposure = 1.0f, rain_weight = in.rain_now ? in.rain_now->rain : 0.0f, shadow = 1.0f;
    std::optional<float> hour_cover; // the generated layers' cover the place's hours give
    // How much the rain and storm laid over the place's hours dim its sun (1: not at all); a game lit by its places'
    // hours dims its sky by as much (below).
    float rain_dim = 1.0f;
    float fog_weight = 0.0f; // the share of the fog the hour table gives
    glm::vec3 hour_fog_color{0.0f};
    float hour_fog_density = 0.0f;
    if (in.table)
    {
        LightingHour a = in.table->hours[size_t(h0)], b = in.table->hours[size_t(h1)];
        if (in.rain_now)
        {
            // The rain as it falls lights the hours by its strength, a storm over it by its share.
            const auto over = [&](const Hours *light, float weight) {
                if (light && weight > 0.0f)
                {
                    LayRain(a, (*light)[size_t(h0)], weight);
                    LayRain(b, (*light)[size_t(h1)], weight);
                }
            };
            over(in.rain_now->rain_light, in.rain_now->rain);
            over(in.rain_now->storm_light, in.rain_now->storm);
        }
        const LightingHour m = MixHour(a, b, f);
        hour_cover = m.cloud_cover;
        hour_sun = Vec(m.sun_color) * m.sun_intensity;
        const LightingHour clear = MixHour(in.table->clear[size_t(h0)], in.table->clear[size_t(h1)], f);
        if (const float clear_luma = Luma(Vec(clear.sun_color) * clear.sun_intensity); clear_luma > 0.0f)
            rain_dim = std::clamp(Luma(hour_sun) / clear_luma, 0.0f, 1.0f);
        hour_fill = Vec(m.ambient_color);
        hour_fill_intensity = m.ambient_intensity;
        hour_exposure = Mix(a.exposure, b.exposure, f);
        shadow = m.shadow_ao;
        if (!in.rain_now)
            rain_weight = Mix(in.table->rain[size_t(h0)] ? 1.0f : 0.0f, in.table->rain[size_t(h1)] ? 1.0f : 0.0f, f);
        s.bloom_intensity = m.bloom_intensity;
        s.bloom_threshold = m.bloom_threshold;
        s.bloom_soft = m.bloom_soft_threshold;
        s.emission = a.emission;
        // Fog densities are per 100 m in the presets.
        const float wa = a.fog ? 1.0f - f : 0.0f, wb = b.fog ? f : 0.0f;
        fog_weight = wa + wb;
        if (fog_weight > 0.0f)
        {
            hour_fog_density = (wa * (a.fog ? a.fog->density : 0.0f) + wb * (b.fog ? b.fog->density : 0.0f)) * 0.01f;
            hour_fog_color = (wa * (a.fog ? Vec(a.fog->color) : glm::vec3(0.0f)) +
                              wb * (b.fog ? Vec(b.fog->color) : glm::vec3(0.0f))) /
                             fog_weight;
        }
    }

    // The sun and moon, the periods of the day. A game lit by its periods passes them at their transition hours; in
    // a game lit by its hours they follow the sun of the sky it draws, so that the sky, the clouds, the sea and the
    // light take the sunset's look as that sun sets, not at a clock hour (SunPeriods). Every blend by the periods
    // below takes this one mix.
    const scene_data::TimeOfDay &tod = in.time_of_day;
    const SkyArc arc{tod.sun_height, tod.sun_azimuth};
    const Celestial c = EvaluateCelestial(tod.celestial, h, in.sun_arc.value_or(arc), arc);
    const bool by_sun = !tod.enabled;
    const PeriodMix mix = by_sun ? SunPeriods(c.sun_dir.y, Wrap24(h - 0.5f * (kSunriseHour + kSunsetHour)) >= 12.0f)
                                 : MixPeriods(tod.transition_hours, h);
    const auto mix_of = [&](const scene_data::TransitionHours &hours) { return by_sun ? mix : MixPeriods(hours, h); };
    s.periods = PeriodShares(mix);
    s.sun_dir = c.sun_dir;
    s.moon_dir = c.moon_dir;
    s.twilight = c.twilight;
    s.light_dir = c.moon_shadows ? c.moon_dir : c.sun_dir;
    s.light_is_sun = !c.moon_shadows && c.sun_dir.y > 0.0f;
    s.light_shadows = s.light_dir.y > 0.0f;
    s.shadow_strength = shadow * c.shadow_fade;
    s.legacy_materials = !tod.enabled;
    if (tod.enabled)
        s.surface_scale = kSurfaceScale;
    s.fill_diffuse_sky_only = in.shading.fill_diffuse_sky_only;
    s.occlusion_ambient_only = in.shading.occlusion_ambient_only;
    if (s.sky_drawn)
    {
        // The sky: the periods' radiances, the discs and the clouds. The sun's colour is the periods' between the end
        // of dawn and the start of the night, never the night's; the moon's is the night's. Where the periods light the
        // scene the rain's light replaces theirs while it rains, which then also lights the clouds and tints the discs.
        const float w = tod.enabled ? std::clamp(1.0f - rain_weight, 0.0f, 1.0f) : 1.0f;
        const TimeOfDayPeriod p = PeriodAt(tod, mix);
        s.sky_day = Vec(p.sky_day_radiance);
        s.sky_night = Vec(p.sky_night_radiance);
        // The sun's colour: the mix without the night (by the sun: its dawn or sunset alone once it is down).
        const PeriodMix sun_mix =
            !by_sun ? MixPeriods(tod.transition_hours, std::clamp(h, tod.transition_hours[1], tod.transition_hours[6]))
            : mix.from == scene_data::kNight ? PeriodMix{mix.to, mix.to, 0.0f}
                                             : mix;
        const TimeOfDayPeriod day = PeriodAt(tod, sun_mix);
        const TimeOfDayPeriod &night = tod.periods[scene_data::kNight];
        s.sun_light = glm::mix(hour_sun, Vec(day.light_color) * day.light_intensity, w) * c.sun_weight;
        s.moon_light = glm::mix(hour_sun, Vec(night.light_color) * night.light_intensity, w) * (1.0f - c.sun_weight);
        // A game lit by its places' hours has one clear sky for every weather: under a rain or a storm the sky, its
        // clouds and the light on them dim as much as the rain's or the storm's hour dims the place's sun.
        if (!tod.enabled)
        {
            s.sky_day *= rain_dim;
            s.sky_night *= rain_dim;
            s.sun_light *= rain_dim;
            s.moon_light *= rain_dim;
        }
        s.sun_size = tod.enabled ? kSunSize : in.disc_sizes.x;
        s.moon_size = tod.enabled ? kMoonSize : in.disc_sizes.y;
        const scene_data::TexturedClouds *clouds =
            in.atmosphere && in.atmosphere->textured_clouds && in.atmosphere->textured_clouds->enabled
                ? &*in.atmosphere->textured_clouds
                : nullptr;
        s.cloud_look = EvaluateCloudLook(clouds ? clouds->periods : EngineCloudPeriods(), mix);
        if (in.atmosphere && in.atmosphere->sky_appearance && in.atmosphere->sky_appearance->enabled)
            s.sky_look = EvaluateSkyLook(*in.atmosphere->sky_appearance, mix);
        if (CloudFiles(in.atmosphere))
            for (size_t i = 0; i < clouds->rotation_speeds.size(); ++i)
                s.cloud_spin[i] = clouds->rotation_speeds[i] * kCloudSpinPerSpeed;
        else
            s.cloud_drift = WindCloudDrift(in.wind_dir, in.wind_speed);
        s.cloud_shade_drift = WindCloudDrift(in.wind_dir, std::max(in.wind_speed, kLeastCloudWind))[1];
    }
    if (tod.enabled && in.sky)
    {
        // The weather keeps the direct light and the fill while it rains. The fill multiplies the drawn sky's light.
        const float w = std::clamp(1.0f - rain_weight, 0.0f, 1.0f);
        const TimeOfDayPeriod p = PeriodAt(tod, mix);
        s.fill_color = glm::mix(hour_fill, Vec(p.sky_fill_color), w);
        s.fill_intensity = Mix(hour_fill_intensity, p.sky_fill_intensity, w);
        s.sky_fill = s.fill_color * s.fill_intensity;
        s.sky_tint = Vec(p.diffuse_sky_tint);
        s.ground_fill = Vec(p.ground_color) * p.ground_intensity;
        s.light_color = s.sun_light + s.moon_light;
        s.shadow_strength = Mix(shadow, p.shadow_strength, w) * c.shadow_fade;
    }
    else
    {
        if (tod.enabled)
        {
            // Indoors that game lights by the clear sky of the hour as outdoors (its sky cube is made indoors too),
            // times the place's own hour fill; its interior volumes then recolour it (the renderer).
            const TimeOfDayPeriod p = PeriodAt(tod, mix);
            s.sky_fill = hour_fill * hour_fill_intensity;
            s.sky_tint = Vec(p.diffuse_sky_tint);
            s.ground_fill = Vec(p.ground_color) * p.ground_intensity;
            s.sky_day = Vec(p.sky_day_radiance);
            s.sky_night = Vec(p.sky_night_radiance);
        }
        else
            s.ambient = hour_fill * hour_fill_intensity * kPresetFillIrradiance;
        s.fill_color = hour_fill;
        s.fill_intensity = hour_fill_intensity;
        s.light_color = hour_sun;
    }
    if (tod.enabled && !in.inside)
    {
        const TimeOfDayPeriod p = PeriodAt(tod, mix);
        s.exposure = p.base_exposure * std::exp2(p.camera.exposure_ev);
        s.grade = Grade(p.camera, in.shading);
    }
    else
    {
        // Inside, the period's interior camera where the game's hours give one (time_of_day.json), else the game's
        // own camera; the place's hour exposure on top.
        const std::optional<TimeOfDayPeriod> period =
            tod.enabled ? std::optional<TimeOfDayPeriod>(PeriodAt(tod, mix)) : std::nullopt;
        const scene_data::ToneMapping *camera =
            period && !period->interior_camera.type.empty() ? &period->interior_camera : in.camera;
        s.exposure = hour_exposure * (camera ? camera->base_exposure * std::exp2(camera->exposure_ev) : 1.0f);
        if (camera)
            s.grade = Grade(*camera, in.shading);
    }
    // The sea's glare (State::water_light): a game lit by its places' hours takes the sun and moon of the periods'
    // sky its water mirrors, at the periods' exposure, the moon at the light the glare was made for.
    s.water_light = s.light_color;
    if (!tod.enabled && in.sky)
    {
        const TimeOfDayPeriod p = PeriodAt(tod, mix);
        const float moon = tod.periods[scene_data::kNight].light_intensity;
        const glm::vec3 moon_light = moon > 0.0f ? s.moon_light * (kWaterMoonLight / moon) : glm::vec3(0.0f);
        s.water_light = (s.sun_light + moon_light) * (p.base_exposure * std::exp2(p.camera.exposure_ev) / s.exposure);
    }
    // Without the place's hours the period's bloom and emission.
    if (tod.enabled && !in.table)
    {
        const TimeOfDayPeriod p = PeriodAt(tod, mix);
        s.bloom_intensity = p.bloom_intensity;
        s.bloom_threshold = p.bloom_threshold;
        s.bloom_soft = p.bloom_soft_threshold;
        s.emission = p.emission;
    }

    // Fog: the hour table's where it has fog, the atmosphere's height fog for the rest.
    glm::vec3 period_fog_color{0.0f};
    float period_density = 0.0f;
    if (in.atmosphere && in.atmosphere->height_fog)
        if (const auto &profile = in.sea ? in.atmosphere->sea : in.atmosphere->land; profile && profile->enabled)
        {
            const PeriodMix m = mix_of(profile->transition_hours);
            const scene_data::HeightFogPeriod &a = profile->periods[size_t(m.from)],
                                              &b = profile->periods[size_t(m.to)];
            period_density = Mix(1.0f / a.attenuation_distance, 1.0f / b.attenuation_distance, m.t);
            // A period that takes the sky's colour gives the fog its sky times the tint instead of its own colour; the
            // game's engine blends that choice between two periods as a weight.
            const float from_sky = Mix(a.sky_color ? 1.0f : 0.0f, b.sky_color ? 1.0f : 0.0f, m.t);
            period_fog_color = glm::mix(Vec(a.color), Vec(b.color), m.t) * (1.0f - from_sky);
            s.fog_sky_tint = glm::mix(Vec(a.tint), Vec(b.tint), m.t) * from_sky * (1.0f - fog_weight);
            s.fog_base = Mix(a.base_height, b.base_height, m.t);
            s.fog_layer = Mix(a.maximum_height - a.base_height, b.maximum_height - b.base_height, m.t);
            s.fog_start = Mix(a.start_distance, b.start_distance, m.t);
            s.fog_end = Mix(a.max_distance, b.max_distance, m.t);
            s.fog_max = Mix(a.max_opacity, b.max_opacity, m.t);
        }
    s.fog_density = hour_fog_density + (1.0f - fog_weight) * period_density;
    s.fog_color = fog_weight * hour_fog_color + (1.0f - fog_weight) * period_fog_color;
    s.fog_from_horizon = !tod.enabled && in.sky;
    if (in.atmosphere && in.atmosphere->light_shafts && in.atmosphere->light_shafts->enabled && in.sky)
    {
        const scene_data::LightShafts &shafts = *in.atmosphere->light_shafts;
        const PeriodMix m = mix_of(shafts.transition_hours);
        const auto mixed = [&](const std::array<float, scene_data::kPeriods> &v) {
            return Mix(v[size_t(m.from)], v[size_t(m.to)], m.t);
        };
        s.shaft_intensity = mixed(s.light_is_sun ? shafts.sun_intensity : shafts.moon_intensity);
        s.shaft_length = mixed(shafts.length);
        s.shaft_falloff = mixed(shafts.falloff);
        s.shaft_radius = s.light_is_sun ? shafts.sun_radius : shafts.moon_radius;
        s.shaft_near_fade = shafts.near_fade;
    }
    if (in.atmosphere && in.atmosphere->far_haze && in.atmosphere->far_haze->enabled && in.sky)
    {
        const scene_data::FarHaze &haze = *in.atmosphere->far_haze;
        const PeriodMix m = mix_of(haze.transition_hours);
        s.fog_start = haze.start_distance;
        s.fog_max = Mix(haze.max_opacity[size_t(m.from)], haze.max_opacity[size_t(m.to)], m.t);
    }

    // The haze band at the horizon.
    if (in.atmosphere && in.atmosphere->horizon_haze && in.atmosphere->horizon_haze->enabled && s.sky_drawn)
    {
        const scene_data::HorizonHaze &haze = *in.atmosphere->horizon_haze;
        const PeriodMix m = mix_of(haze.transition_hours);
        const scene_data::HazeColor &a = haze.colors[size_t(m.from)], &b = haze.colors[size_t(m.to)];
        s.haze_from_sky = haze.sky_color;
        s.haze_color = haze.sky_color ? glm::mix(Vec(a.tint) * a.brightness, Vec(b.tint) * b.brightness, m.t)
                                      : glm::mix(Vec(a.radiance) * a.brightness, Vec(b.radiance) * b.brightness, m.t);
        s.haze = haze.intensity;
        s.haze_height = std::sin(glm::radians(haze.sky_width_degrees));
        s.haze_edge = haze.edge_fade;
        s.haze_sample = glm::radians(haze.sample_elevation_degrees);
    }

    // The scripts' weather: clouds, rain, the rain clouds' cover and the wetness after a rain.
    if (in.weather)
    {
        const WeatherHour &a = in.weather->hours[size_t(h0)], &b = in.weather->hours[size_t(h0 + 1)];
        // The scripts' own scale: they make a rain's intensity a fifth of its cloud density (WhrRain.c).
        s.clouds = std::clamp(Mix(a.cloud_density, b.cloud_density, f) / 5.0f, 0.0f, 1.0f);
        s.rain = Mix(a.rain_intensity, b.rain_intensity, f);
        const auto wet = [](const WeatherHour &x) { return x.rain || x.storm; };
        const bool previous = h0 == 0 ? in.weather->pre_rain > 0.0f : wet(in.weather->hours[size_t(h0 - 1)]);
        const float rise = Smooth01(f);
        s.rain_clouds = wet(a) || (previous && wet(b)) ? 1.0f : wet(b) ? rise : previous ? 1.0f - rise : 0.0f;
        s.overcast = s.rain_clouds;
        // In a rainy hour its intensity (rising over the hour before it, which the scripts also mark rainy); after
        // it the last rain dries from the hour it stopped. That engine also cuts the drying short at the hour plus
        // the wetness when a place is entered, but not in play: here as in play.
        if (a.rain)
            s.wetness = a.rain_intensity > 0.0f ? a.rain_intensity : s.rain;
        else
            for (int p = h0; p >= 0; --p)
                if (const float left = in.weather->hours[size_t(p)].post_rain; left > 0.0f)
                {
                    s.wetness = WetnessAfter(left, h - float(p));
                    break;
                }
        s.lightning = a.lightning;
        s.tornado = a.tornado;
        s.rainbow = a.rainbow;
    }
    else
    {
        // Without the rows of the day the place's hours give the clouds and the rain falls as it does now.
        s.clouds = std::clamp(hour_cover.value_or(0.0f), 0.0f, 1.0f);
        if (in.rain_now)
            s.rain = s.rain_clouds = s.overcast = std::clamp(in.rain_now->rain, 0.0f, 1.0f);
    }
    if (in.sky)
    {
        // It gathers before the sunrise and is gone once the sun has warmed the air.
        const float thick = glm::smoothstep(4.5f, 6.0f, in.hour) * (1.0f - glm::smoothstep(7.0f, 9.5f, in.hour)) *
                            (1.0f - s.rain) * (1.0f - glm::smoothstep(kMistWind, kNoMistWind, in.wind_speed));
        s.mist = (in.sea ? kSeaMist : kLandMist) * thick;
        s.fog_grey = kMistGrey * thick;
        s.fog_start *= 1.0f - thick; // a far haze's clear air before it
    }
    if (CloudFiles(in.atmosphere))
        s.cloud_shade_cover = kFileCloudCover;
    else if (s.clouds > 0.0f)
        s.cloud_shade_cover = std::min(s.clouds + kThinClouds, 1.0f);
    return s;
}

void LightningFlash::Start(float seconds, int pulses, Source source)
{
    if (duration_ > 0.0f || seconds <= 0.0f)
        return;
    time_ = 0.0f;
    duration_ = seconds;
    pulses_ = std::max(pulses, 1);
    source_ = source;
}

float LightningFlash::Advance(float seconds, float hour)
{
    if (duration_ <= 0.0f)
        return 1.0f;
    time_ = std::min(time_ + seconds, duration_);
    if (time_ >= duration_)
    {
        duration_ = 0.0f;
        return 1.0f;
    }
    const float p = std::fmod(time_ / duration_ * float(pulses_), 1.0f);
    const float pulse = std::min((1.0f - p) / 0.9f, p * 10.0f);
    const int h = int(Wrap24(hour));
    const bool day = h >= 6 && h <= 19;
    const float peak = !day ? 40.0f : source_ == Source::Message ? 0.5f : 1.0f;
    return 1.0f + pulse * (peak - 1.0f);
}

void ApplyFlash(State &state, float multiplier)
{
    state.sky_day *= multiplier;
    state.sky_night *= multiplier;
    state.fill_intensity *= multiplier;
    state.ambient *= multiplier;
}

float WindGusts::Random(float lo, float hi)
{
    random_ = random_ * 1664525u + 1013904223u;
    return lo + (hi - lo) * float(random_ >> 8) / float(1u << 24);
}

void WindGusts::Enter(Phase phase)
{
    phase_ = phase;
    time_ = 0.0f;
    switch (phase)
    {
    case Phase::Rise:
        peak_ = Random(1.3f, 1.5f);
        duration_ = Random(10.0f, 15.0f);
        break;
    case Phase::Hold:
    case Phase::Fall:
        duration_ = Random(4.0f, 8.0f);
        break;
    case Phase::Wait:
        duration_ = Random(30.0f, 50.0f);
        break;
    }
}

float WindGusts::Advance(float seconds, bool raining)
{
    if (phase_ == Phase::Wait && !raining)
    {
        time_ = 0.0f; // the wait counts only while it rains
        return gain_ = 1.0f;
    }
    time_ += seconds;
    if (time_ >= duration_)
        Enter(phase_ == Phase::Rise   ? Phase::Hold
              : phase_ == Phase::Hold ? Phase::Fall
              : phase_ == Phase::Fall ? Phase::Wait
                                      : Phase::Rise);
    const float t = duration_ > 0.0f ? std::min(time_ / duration_, 1.0f) : 1.0f;
    switch (phase_)
    {
    case Phase::Rise:
        gain_ = 1.0f + (peak_ - 1.0f) * t;
        break;
    case Phase::Hold:
        gain_ = peak_;
        break;
    case Phase::Fall:
        gain_ = peak_ + (1.0f - peak_) * t;
        break;
    case Phase::Wait:
        gain_ = 1.0f;
        break;
    }
    return gain_;
}

} // namespace storm::environment
