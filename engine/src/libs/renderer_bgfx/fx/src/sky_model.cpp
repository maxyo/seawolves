#include "storm/fx/sky_model.hpp"

#include "storm/fx/color_lut.hpp"

#include <algorithm>
#include <cmath>

namespace storm::fx
{
namespace
{
constexpr float kPi = 3.14159265358979f;

// The clear air: fs_fx_sky.sc's fxAirPath .. fxEveningSky, function by function (the comments are there).
constexpr float kPlanet = 6371000.0f;
constexpr float kMoleculeTop = 8228.0f, kHazeTop = 1800.0f, kOzoneFloor = 30000.0f, kOzoneCeiling = 38228.0f;
constexpr float kHazeScatter = 16e-6f;
constexpr glm::vec3 kMoleculeScatter{5.6e-6f, 1.25e-5f, 2.9e-5f};
constexpr glm::vec3 kOzoneAbsorb{2.0556e-6f, 4.9788e-6f, 2.136e-7f};

float AirPath(float s, float top)
{
    const float q = top * (2.0f * kPlanet + top);
    const float rise = s * kPlanet;
    const float span = std::sqrt(rise * rise + q) + std::fabs(rise);
    return rise > 0.0f ? q / span : span;
}

glm::vec3 AirColumns(float s)
{
    return {AirPath(s, kMoleculeTop), AirPath(s, kHazeTop), AirPath(s, kOzoneCeiling) - AirPath(s, kOzoneFloor)};
}

glm::vec3 Extinction(glm::vec3 columns)
{
    return kMoleculeScatter * columns.x + glm::vec3(kHazeScatter * columns.y) + kOzoneAbsorb * columns.z;
}

glm::vec3 PassedShare(glm::vec3 a, glm::vec3 b)
{
    glm::vec3 share;
    for (int i = 0; i < 3; ++i)
    {
        const float gap = std::fabs(a[i] - b[i]);
        const float mean = gap <= 0.01f ? 1.0f - gap * (0.5f - gap / 6.0f) : (1.0f - std::exp(-gap)) / gap;
        share[i] = std::exp(-std::min(a[i], b[i])) * mean;
    }
    return share;
}

float HazeLobe(float mu, float height)
{
    const float g = 0.776f - 0.15f * height;
    return (0.512f + 0.1f * height) * (1.0f - g * g) * std::pow(1.0f + g * g - 2.0f * g * mu, -1.5f);
}

float GrazingElevation(float y)
{
    return 0.5f * (y + std::sqrt(y * y + 0.0009f));
}

float LowLight(float y, float top)
{
    return 0.5f + 0.5f * std::cos(kPi * glm::clamp(y / top, 0.0f, 1.0f));
}

glm::vec3 Reddening(glm::vec3 depth)
{
    return glm::exp(-1.5f * (depth - std::min({depth.r, depth.g, depth.b})));
}

float BearingCos(glm::vec3 a, glm::vec3 b)
{
    const glm::vec2 ha{a.x, a.z}, hb{b.x, b.z};
    return glm::dot(ha, hb) / std::max(glm::length(ha) * glm::length(hb), 0.0001f);
}

float Max3(glm::vec3 v)
{
    return std::max({v.r, v.g, v.b});
}

glm::vec3 EveningSky(glm::vec3 sky, glm::vec3 dir, glm::vec3 sun, glm::vec3 reddened, glm::vec3 day)
{
    const float setting = LowLight(sun.y, 0.42f);
    if (setting <= 0.0f)
        return sky;
    const float low = std::exp(-3.0f * std::fabs(dir.y));
    const float facing = 0.5f + 0.5f * BearingCos(dir, sun);
    const glm::vec3 blue = kMoleculeScatter / kMoleculeScatter.b;
    const glm::vec3 overhead = glm::mix(blue, 0.5f * (reddened + blue), low);
    const glm::vec3 tone =
        glm::mix(overhead, glm::mix(reddened, glm::vec3(1.0f, 0.45f, 0.2f), 0.35f), low * facing * facing);
    const glm::vec3 toned = glm::mix(sky, Max3(sky) * tone, setting * (0.55f + 0.35f * low));
    const float afterglow = std::max(std::sin(kPi * glm::clamp((sun.y + 0.21f) * 2.5f, 0.0f, 1.0f)), 0.0f);
    return toned + day * glm::mix(blue * 0.085f, tone * 0.16f, low) * afterglow;
}
} // namespace

glm::vec4 SkyAtmosphere(const WeatherInput &w, glm::vec3 dir, glm::vec3 light, bool by_sun)
{
    const glm::vec3 columns = AirColumns(dir.y);
    const glm::vec3 towards_light = Extinction(AirColumns(by_sun ? GrazingElevation(light.y) : light.y));
    const glm::vec3 passed = PassedShare(Extinction(columns), towards_light) * (0.6f + 0.3f * light.y);
    const float mu = std::max(glm::dot(dir, light), 0.0f);
    const glm::vec3 molecules = kMoleculeScatter * (columns.x * (1.12f + 0.4f * mu * mu));
    const float haze = kHazeScatter * columns.y * HazeLobe(mu, light.y);
    const glm::vec3 night = glm::clamp(w.sky_night * (molecules + haze) * passed, 0.0f, 100.5f);
    if (!by_sun)
        return {night, towards_light.x};
    const glm::vec3 reddened = Reddening(towards_light);
    const glm::vec3 haze_tint = glm::mix(glm::vec3(0.82f), 0.3f * reddened, LowLight(light.y, 0.3f));
    const glm::vec3 sky = glm::clamp(w.sky_day * (molecules + haze * haze_tint) * passed, 0.0f, 100.5f);
    return {EveningSky(sky, dir, light, reddened, w.sky_day), towards_light.x};
}

glm::vec3 ClearSkyRadiance(const WeatherInput &w, glm::vec3 dir)
{
    const glm::vec4 by_sun = w.daylight > 0.0f ? SkyAtmosphere(w, dir, w.sun_dir, true) : glm::vec4(0.0f);
    const glm::vec4 by_moon = w.daylight < 1.0f ? SkyAtmosphere(w, dir, w.moon_dir, false) : glm::vec4(0.0f);
    return glm::vec3(glm::mix(by_moon, by_sun, w.daylight));
}

float SkyHazeAmount(const WeatherInput &w, float dir_y)
{
    if (w.haze <= 0.0f)
        return 0.0f;
    const float t = glm::clamp(
        (1.0f - std::fabs(dir_y) / std::max(w.haze_height, 1e-3f)) / std::max(w.haze_edge, 0.05f), 0.0f, 1.0f);
    return w.haze * t * t * (3.0f - 2.0f * t);
}

namespace
{
// The clouds' light: fs_fx_sky.sc's fxSixWayLight .. fxCloudShade, function by function (the comments are there).
float SixWayLight(glm::vec3 plus_axes, glm::vec3 minus_axes, glm::vec3 l)
{
    const glm::vec3 up = glm::max(l, 0.0f), down = glm::min(l, 0.0f);
    return glm::dot(plus_axes, up * up) + glm::dot(minus_axes, down * down);
}

float Contrast(float value, float brightest, float contrast)
{
    const float scale = std::max(brightest, 0.0001f);
    return scale * std::pow(glm::clamp(value / scale, 0.0f, 1.0f), glm::clamp(contrast, 0.5f, 2.0f));
}

float SilverLining(float opacity, float facing, float body_height, float strength, float radius, float is_sun,
                   bool game_terms)
{
    const float unit = std::max(1.0f - std::cos(glm::radians(glm::clamp(radius, 0.5f, 45.0f))), 0.000001f);
    const float off = std::max(1.0f - glm::clamp(facing, -1.0f, 1.0f), 0.0f) / unit;
    const float glow = glm::mix(0.75f, 0.20f, is_sun) * std::exp(-2.7725887f * off);
    const float spot = glm::mix(1.25f, 3.80f, is_sun) * std::exp(-0.6931472f * glm::mix(24.0f, 80.0f, is_sun) * off);
    const float clear = 1.0f - glm::clamp(opacity, 0.0f, 1.0f);
    float through = 1.0f - clear * clear;
    if (game_terms)
        through *= 1.0f - 0.82f * glm::smoothstep(0.42f, 0.96f, 1.0f - clear);
    return (glow + spot) * through * std::max(strength, 0.0f) * glm::smoothstep(-0.02f, 0.02f, body_height);
}

float SoftMax(float a, float b, float k)
{
    const float h = std::max(k - std::fabs(a - b), 0.0f) / std::max(k, 0.000001f);
    return std::max(a, b) + 0.25f * k * h * h;
}

float BodyResponse(glm::vec3 plus_axes, glm::vec3 minus_axes, float brightest, float opacity, glm::vec3 body,
                   glm::vec3 view, glm::vec2 lining, float is_sun, float contrast, bool game_terms)
{
    const float response = Contrast(SixWayLight(plus_axes, minus_axes, body), brightest, contrast);
    const float through = SilverLining(opacity, glm::dot(view, body), body.y, lining.x, lining.y, is_sun, game_terms);
    return SoftMax(response, through, 0.5f * through);
}

glm::vec3 CloudSunColour(glm::vec3 light, float sun_height, float evening_share, float heat, glm::vec3 &underside)
{
    const float strongest = Max3(light);
    const float set = 1.0f - glm::smoothstep(0.02f, 0.22f, sun_height);
    const glm::vec3 evening = strongest * glm::mix(glm::vec3(1.0f, 0.52f, 0.16f), glm::vec3(1.0f, 0.26f, 0.025f), set);
    underside = glm::mix(light, strongest * glm::vec3(1.0f, 0.10f, 0.015f), glm::clamp(heat, 0.0f, 1.0f));
    return glm::mix(light, glm::mix(light, evening, evening_share), heat);
}

float UndersideGlow(float from_below, float base_glow, glm::vec3 view, glm::vec3 sun, float evening_share)
{
    const float rising = glm::smoothstep(-0.02f, 0.02f, sun.y) * (1.0f - glm::smoothstep(0.0f, 0.18f, sun.y));
    return std::max(from_below, 0.0f) * std::max(base_glow, 0.0f) * glm::smoothstep(-0.35f, 1.0f, glm::dot(view, sun)) *
           rising * evening_share;
}

float Luma(glm::vec3 c)
{
    return glm::dot(c, kLumaRec709);
}
} // namespace

glm::vec3 CloudTopsTint(const WeatherInput &w, glm::vec3 plus_axes, glm::vec3 minus_axes, glm::vec3 view)
{
    const float top = plus_axes.y / std::max(plus_axes.y + minus_axes.y, 0.0001f);
    const float exposed = glm::smoothstep(0.46f, 0.82f, top);
    const float low_sun = glm::smoothstep(-0.075f, 0.025f, w.sun_dir.y) * glm::clamp(w.cloud_look.w, 0.0f, 1.0f);
    const float moon_energy =
        w.moon_size > 0.0f ? Luma(glm::max(w.moon_light, 0.0f)) * std::max(w.cloud_tint.w, 0.0f) : 0.0f;
    const float moon_in_view = glm::smoothstep(0.0f, 0.018f, moon_energy) * glm::smoothstep(0.0f, 0.03f, w.moon_dir.y) *
                               glm::smoothstep(-0.10f, 0.95f, glm::dot(view, w.moon_dir));
    const glm::vec3 warm = glm::mix(glm::vec3(0.83f, 0.87f, 0.96f), glm::vec3(1.77f, 1.16f, 0.78f), exposed);
    const glm::vec3 pale = glm::mix(glm::vec3(0.78f, 0.82f, 0.86f), glm::vec3(1.46f, 1.43f, 1.35f), exposed);
    const float night = 1.0f - glm::clamp(w.daylight, 0.0f, 1.0f);
    return glm::mix(glm::vec3(1.0f), pale, night * moon_in_view * (1.0f - low_sun)) *
           glm::mix(glm::vec3(1.0f), warm, low_sun * glm::smoothstep(-0.30f, 0.94f, glm::dot(view, w.sun_dir)));
}

glm::vec4 CloudShade(const WeatherInput &w, const CloudLayers &layers, glm::vec3 plus_axes, glm::vec3 minus_axes,
                     float opacity, float ambient, glm::vec3 view, glm::vec3 sky, glm::vec3 sky_light)
{
    const glm::vec4 &evening = w.cloud_sunset, &hour = w.cloud_day, &far_side = w.cloud_twilight;
    const glm::vec3 sun = w.sun_dir;
    const bool game_terms = GameCloudTerms(w, layers);
    const float evening_share = glm::clamp(w.cloud_look.w, 0.0f, 1.0f);
    const float brightest = Max3(glm::max(plus_axes, minus_axes));
    const float edges = glm::mix(1.0f, glm::clamp(w.cloud_look.z, 0.0f, 4.0f),
                                 1.0f - glm::smoothstep(0.20f, 0.95f, glm::clamp(opacity, 0.0f, 1.0f)));

    const float sky_luma = Luma(glm::max(sky, 0.0f));
    const glm::vec3 hue = glm::max(sky, 0.0f) * (Luma(w.fill_color) / std::max(sky_luma, 0.0001f));
    const glm::vec3 fill_colour =
        glm::mix(w.fill_color, hue, glm::clamp(hour.z, 0.0f, 1.0f) * glm::smoothstep(0.0f, 0.01f, sky_luma));
    const float fill_strength = layers.ambient_strength * std::max(hour.y, 0.0f) * CloudFill(w, sky_luma, game_terms);
    const glm::vec3 from_sky = ambient * fill_colour * fill_strength;

    const float sunlight = std::max(hour.x, 0.0f) * glm::mix(1.0f, std::max(evening.x, 0.0f), evening_share) * edges;
    glm::vec3 underside;
    const glm::vec3 sun_colour = CloudSunColour(w.sun_light, sun.y, evening_share, evening.z, underside);
    const float sun_response = BodyResponse(plus_axes, minus_axes, brightest, opacity, sun, view,
                                            {w.cloud_transmission.x, w.cloud_transmission.z}, 1.0f, hour.w, game_terms);
    const glm::vec3 from_sun = sun_colour * (sun_response * sunlight);
    glm::vec3 light = from_sun + from_sky;

    if (const float sun_luma = Luma(glm::max(from_sun, 0.0f)); sun_luma > 0.00001f)
    {
        const float both = Luma(glm::max(light, 0.0f));
        const float lit =
            glm::clamp(SixWayLight(plus_axes, minus_axes, sun) / std::max(brightest, 0.0001f), 0.0f, 1.0f);
        const float recolour = glm::clamp(evening.w, 0.0f, 1.0f) * lit *
                               glm::clamp(sun_luma / std::max(both, 0.00001f), 0.0f, 1.0f) * evening_share;
        light = glm::mix(light, from_sun * (both / sun_luma), recolour);
    }
    light += underside * (UndersideGlow(minus_axes.g, evening.y, view, sun, evening_share) * sunlight);

    const float half_width = std::sin(glm::radians(glm::clamp(far_side.y, 15.0f, 180.0f) * 0.5f));
    const float bearing =
        (view.x * sun.x + view.z * sun.z) / std::sqrt(std::max(sun.x * sun.x + sun.z * sun.z, 0.000001f));
    const float away =
        (1.0f - glm::smoothstep(-half_width, half_width, bearing)) * evening_share * glm::clamp(far_side.x, 0.0f, 1.0f);
    const glm::vec3 tint = glm::clamp(glm::vec3(w.cloud_tint), 0.0f, 1.0f);
    const float tint_luma = std::min(Luma(glm::max(fill_colour, 0.0f)), sky_luma) * std::max(far_side.z, 0.0f);
    light = glm::mix(light, ambient * fill_strength * tint_luma / std::max(Luma(tint), 0.0001f) * tint, away);
    light = glm::mix(light, sky * opacity, 0.25f * away * (1.0f - glm::smoothstep(0.0f, 0.18f, std::fabs(view.y))));

    if (Max3(w.moon_light) > 0.0f)
        light +=
            w.moon_light * (BodyResponse(plus_axes, minus_axes, brightest, opacity, w.moon_dir, view,
                                         {w.cloud_transmission.y, w.cloud_transmission.w}, 0.0f, hour.w, game_terms) *
                            edges * std::max(w.cloud_tint.w, 0.0f));
    if (game_terms)
        light *= CloudTopsTint(w, plus_axes, minus_axes, view);
    light *= std::max(w.cloud_look.x, 0.0f);
    // A generated layer takes the clear sky's own light by its ambient response (SkyState::cloud_light).
    if (!layers.from_files)
        light += ambient * sky_light;
    return {light, opacity};
}

glm::vec3 SkyUnderRain(const WeatherInput &w, const CloudLayers &layers, glm::vec3 dir, glm::vec3 sky_light)
{
    const CloudMeans &rain = layers.rain.means;
    const glm::vec3 sky = ClearSkyRadiance(w, dir);
    if (w.rain_clouds <= 0.0f || rain.opacity <= 0.0f)
        return sky;
    const glm::vec3 deck =
        glm::vec3(CloudShade(w, layers, rain.positive, rain.negative, 1.0f, rain.ambient, dir, sky, sky_light));
    return glm::mix(sky, deck, glm::clamp(w.rain_clouds, 0.0f, 1.0f));
}

bool GameCloudTerms(const WeatherInput &weather, const CloudLayers &layers)
{
    return layers.from_files && weather.sky_fill != glm::vec3(0.0f);
}

float CloudFill(const WeatherInput &weather, float sky_luma, bool game_terms)
{
    if (!game_terms)
        return weather.fill_intensity;
    return weather.fill_intensity * std::sqrt(glm::clamp(sky_luma, 0.0f, 1.0f));
}

CloudMeans MeasureCloudMeans(const CloudCube &cube, float ambient_scale, bool has_ambient)
{
    // Every texel above the horizon by its solid angle times its height (the cosine about the vertical); the faces'
    // texel heights in bgfx's order (+x, -x, +y, -y, +z, -z), rows from the top.
    const int n = cube.size;
    double weight = 0.0, opacity = 0.0, ambient = 0.0;
    glm::dvec3 positive{0.0}, negative{0.0};
    for (int face = 0; face < 6; ++face)
    {
        if (face == 3)
            continue; // -y: under the horizon
        for (int row = 0; row < n; ++row)
            for (int column = 0; column < n; ++column)
            {
                const double s = 2.0 * (column + 0.5) / n - 1.0, t = 2.0 * (row + 0.5) / n - 1.0;
                const double length = std::sqrt(1.0 + s * s + t * t);
                const double height = (face == 2 ? 1.0 : -t) / length;
                if (height <= 0.0)
                    continue;
                const double w = height / (length * length * length);
                const size_t at = (static_cast<size_t>(face) * n * n + static_cast<size_t>(row) * n + column) * 4;
                const uint8_t *a = &cube.a[at], *b = &cube.b[at];
                const auto response = [](const uint8_t *t) {
                    return glm::dvec3(DecodeResponse(t[0]), DecodeResponse(t[1]), DecodeResponse(t[2]));
                };
                weight += w;
                opacity += w * a[3] / 255.0;
                ambient += w * b[3] / 255.0;
                positive += w * response(a);
                negative += w * response(b);
            }
    }
    CloudMeans means;
    if (weight <= 0.0 || opacity <= 0.0)
        return means;
    // The texels hold their responses times their opacity: over the opacity's sum they are an opaque cloud's.
    const double scale = cube.radiance_scale / opacity;
    const auto level = [](glm::dvec3 v) { return glm::vec3(0.5 * (v.x + v.z), v.y, 0.5 * (v.x + v.z)); };
    means.opacity = static_cast<float>(opacity / weight);
    means.positive = level(positive * scale);
    means.negative = level(negative * scale);
    means.ambient = has_ambient ? static_cast<float>(ambient * scale * ambient_scale)
                                : glm::dot(means.positive + means.negative, glm::vec3(1.0f / 6.0f));
    return means;
}

namespace
{
// A layer's means as the sky draws them now: a generated layer opaque over the weather's cover.
CloudMeans Shown(const CloudLayer &layer, float cover)
{
    if (layer.positive == 0xffff)
        return {};
    CloudMeans m = layer.means;
    if (layer.generated)
        m.opacity *= cover * layer.cover_share;
    return m;
}

// The layer along `dir`: an opaque cloud (the thin edges' extra light and the light through them are a small share
// of a layer's texels) over the share of the sky its mean opacity covers.
glm::vec4 ShadeMeans(const WeatherInput &weather, const CloudLayers &layers, const CloudMeans &m, glm::vec3 dir,
                     glm::vec3 sky, glm::vec3 sky_light)
{
    if (m.opacity <= 0.0f)
        return glm::vec4(0.0f);
    const glm::vec4 cloud = CloudShade(weather, layers, m.positive, m.negative, 1.0f, m.ambient, dir, sky, sky_light);
    return glm::vec4(glm::vec3(cloud) * m.opacity, m.opacity);
}

glm::vec3 InFront(glm::vec4 front, glm::vec3 behind)
{
    return behind * (1.0f - front.a) + glm::vec3(front);
}
} // namespace

SkyState ComputeSky(const WeatherInput &weather, const CloudLayers &layers)
{
    SkyState sky;
    sky.sun_dir = weather.sun_dir;
    sky.fog_density = weather.fog_density;
    sky.fog_layer = weather.fog_layer;
    sky.night = 1.0f - glm::clamp(weather.daylight, 0.0f, 1.0f);
    // The light the sky gives a face looking up: the cosine-weighted mean of the sky above the horizon with its
    // clouds, as Caribbean Legend's irradiance cube holds it (its environment pass draws the sky and the full cloud
    // layers without the discs and leaves the lower hemisphere black; the ground is added apart,
    // environment::ResolveSkyFill). The clouds are each layer's means (CloudMeans) composed as fs_fx_sky.sc's fxClouds
    // composes them. A face turned sideways takes the
    // same sky by its azimuth's mean cosine, sin / pi: the bright band at the horizon weighs most there. Rings even in
    // the zenith angle, each tap weighted for both (their own filter takes 128 cosine taps): 16 x 6 stay within 2 % of
    // a fine sum for both, the haze at the horizon needing the rings rather than the azimuths.
    constexpr int kRings = 16, kRingTaps = 6;
    constexpr float kTaps = static_cast<float>(kRings * kRingTaps);
    std::array<glm::vec3, kRings * kRingTaps> taps{}, clear{};
    std::array<float, kRings * kRingTaps> up_weight{}, side_weight{};
    glm::vec3 dome{0.0f}, clear_side{0.0f};
    for (int k = 0; k < kRings; ++k)
    {
        const float theta = 0.5f * kPi * (static_cast<float>(k) + 0.5f) / static_cast<float>(kRings);
        const float y = std::cos(theta), r = std::sin(theta);
        for (int i = 0; i < kRingTaps; ++i)
        {
            const float angle =
                2.0f * kPi * (static_cast<float>(i) + 0.5f * static_cast<float>(k % 2)) / static_cast<float>(kRingTaps);
            const size_t at = static_cast<size_t>(k * kRingTaps + i);
            taps[at] = {std::cos(angle) * r, y, std::sin(angle) * r};
            // (1 / pi) of the radiance times cos (up) or sin / pi (sideways) over the ring's solid angle.
            up_weight[at] = kPi * y * r / kTaps;
            side_weight[at] = r * r / kTaps;
            clear[at] = ClearSkyRadiance(weather, taps[at]);
            dome += clear[at] * up_weight[at];
            clear_side += clear[at] * side_weight[at];
        }
    }
    sky.dome = dome;
    // A cloud's base and sides face the sky as much as its top: the mean of a face looking up and one looking
    // sideways (the bright band at the horizon, the afterglow).
    sky.cloud_light = layers.from_files ? glm::vec3(0.0f) : 0.5f * (dome + clear_side);
    const glm::vec3 sky_light = sky.cloud_light;
    const CloudMeans rain = Shown(layers.rain, 1.0f);
    {
        const CloudMeans base = Shown(layers.base, weather.clouds), upper = Shown(layers.upper, weather.clouds);
        const float shown = glm::clamp(weather.cloud_look.y, 0.0f, 1.0f);
        const float reveal = glm::clamp(weather.rain_clouds, 0.0f, 1.0f);
        glm::vec3 lit_sum{0.0f}, side_sum{0.0f};
        for (size_t at = 0; at < taps.size(); ++at)
        {
            const glm::vec3 background = clear[at], dir = taps[at];
            const glm::vec4 rain_cloud = reveal > 0.0f
                                             ? ShadeMeans(weather, layers, rain, dir, background, sky_light) * reveal
                                             : glm::vec4(0.0f);
            glm::vec3 result = background;
            if (shown > 0.0f)
            {
                const glm::vec4 lower = ShadeMeans(weather, layers, base, dir, background, sky_light);
                if (lower.a < 1.0f)
                    result = InFront(ShadeMeans(weather, layers, upper, dir, background, sky_light), result);
                result = glm::mix(background, InFront(lower, result), shown);
            }
            const glm::vec3 radiance = glm::max(InFront(rain_cloud, result), 0.0f);
            lit_sum += radiance * up_weight[at];
            side_sum += radiance * side_weight[at];
        }
        sky.irradiance = lit_sum;
        sky.side = side_sum;
    }
    // The fog's sky colour: Caribbean Legend's height fog takes its sky cube (128 texels a face, eight mips) at mip 7,
    // one texel: the plain mean of all its texels, the sky under the horizon and the bright haze in it. A period's
    // mip_max lowers that mip for far fog (to about 5 for the sky at 0.28); the mean stands for those mips here, within
    // about 10 of 255 at the horizon of a noon in their tone curve.
    constexpr int kFaceTexels = 8;
    glm::vec3 mean{0.0f};
    for (int face = 0; face < 6; ++face)
        for (int j = 0; j < kFaceTexels; ++j)
            for (int i = 0; i < kFaceTexels; ++i)
            {
                const float u = 2.0f * (static_cast<float>(i) + 0.5f) / kFaceTexels - 1.0f;
                const float v = 2.0f * (static_cast<float>(j) + 0.5f) / kFaceTexels - 1.0f;
                glm::vec3 d{0.0f};
                d[face / 2] = face % 2 ? -1.0f : 1.0f;
                d[(face / 2 + 1) % 3] = u;
                d[(face / 2 + 2) % 3] = v;
                mean += ClearSkyRadiance(weather, glm::normalize(d));
            }
    sky.mean = mean / static_cast<float>(6 * kFaceTexels * kFaceTexels);
    constexpr int kAzimuths = 16;
    // Under the rain clouds' cover: the haze band's colour round the horizon; the horizon under its haze, on the
    // display's scale.
    for (int i = 0; i < kHazeAzimuths; ++i)
    {
        const float angle = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(kHazeAzimuths);
        sky.haze[size_t(i)] =
            weather.haze_from_sky
                ? weather.haze_color *
                      SkyUnderRain(weather, layers,
                                   glm::normalize(glm::vec3(std::cos(angle), weather.haze_sample, std::sin(angle))),
                                   sky_light)
                : weather.haze_color;
    }
    const float haze = SkyHazeAmount(weather, 0.0f);
    glm::vec3 sum{0.0f};
    // The horizon by the cosine c of each azimuth to the sun's, fitted as h0 + h1 c + h2 c^2 (least squares), in the
    // gamma 2 of the device's fog colour (the horizon's root) that fx_aerial.sh fxHazeColour scales: a ratio of light
    // on an encoded colour squares the horizon's saturation.
    const glm::vec2 sun_level{weather.sun_dir.x, weather.sun_dir.z};
    const float sun_reach = glm::length(sun_level);
    const glm::vec2 to_sun = sun_reach > 1e-4f ? sun_level / sun_reach : glm::vec2(0.0f);
    glm::mat3 normal{0.0f};
    std::array<glm::vec3, 3> moments{};
    for (int i = 0; i < kAzimuths; ++i)
    {
        const float angle = 2.0f * kPi * (static_cast<float>(i) + 0.5f) / static_cast<float>(kAzimuths);
        const glm::vec3 dir{std::cos(angle), 0.0f, std::sin(angle)};
        // Between two of the band's colours, as the drawn sky takes them.
        const float at = (static_cast<float>(i) + 0.5f) * static_cast<float>(kHazeAzimuths) / kAzimuths;
        const int k = static_cast<int>(at);
        const glm::vec3 band = glm::mix(sky.haze[size_t(k)], sky.haze[size_t((k + 1) % kHazeAzimuths)], at - float(k));
        const glm::vec3 here = glm::mix(SkyUnderRain(weather, layers, dir, sky_light), band, haze);
        sum += here;
        const float c = glm::dot(glm::vec2(dir.x, dir.z), to_sun);
        const glm::vec3 basis{1.0f, c, c * c};
        normal += glm::outerProduct(basis, basis);
        const glm::vec3 shown = glm::sqrt(CompressHdr(here, weather.exposure));
        for (int k = 0; k < 3; ++k)
            moments[size_t(k)] += basis[k] * shown;
    }
    sky.horizon = CompressHdr(sum / static_cast<float>(kAzimuths), weather.exposure);
    sky.haze_terms[0].w = 1.0f - weather.fog_max;
    sky.haze_terms[1].w = weather.fog_start;
    sky.haze_terms[3] = {to_sun, 0.0f, 0.0f};
    if (weather.fog_from_horizon && sun_reach > 1e-4f)
    {
        const glm::mat3 inverse = glm::inverse(normal);
        const glm::vec3 mean = glm::sqrt(glm::max(sky.horizon, glm::vec3(1e-4f)));
        for (int k = 0; k < 3; ++k)
        {
            glm::vec3 term{0.0f};
            for (int j = 0; j < 3; ++j)
                term += inverse[j][k] * moments[size_t(j)];
            term /= mean;
            if (k == 0)
                term -= 1.0f;
            sky.haze_terms[size_t(k)] = {term, sky.haze_terms[size_t(k)].w};
        }
    }
    return sky;
}

bool SkyStill(const WeatherInput &a, const WeatherInput &b)
{
    const float turn = std::cos(glm::radians(kSkyStepDegrees));
    if (glm::dot(a.sun_dir, b.sun_dir) < turn || glm::dot(a.moon_dir, b.moon_dir) < turn ||
        a.haze_from_sky != b.haze_from_sky)
        return false;
    const auto near = [](float x, float y) {
        return std::fabs(x - y) <= kSkyStep * std::max({std::fabs(x), std::fabs(y), 1e-4f});
    };
    const auto near3 = [&near](glm::vec3 x, glm::vec3 y) { return near(x.x, y.x) && near(x.y, y.y) && near(x.z, y.z); };
    const auto near4 = [&near3, &near](glm::vec4 x, glm::vec4 y) {
        return near3(glm::vec3(x), glm::vec3(y)) && near(x.w, y.w);
    };
    return near(a.daylight, b.daylight) && near(a.exposure, b.exposure) && near3(a.sky_day, b.sky_day) &&
           near3(a.sky_night, b.sky_night) && near3(a.sun_light, b.sun_light) && near3(a.moon_light, b.moon_light) &&
           near(a.sun_size, b.sun_size) && near(a.moon_size, b.moon_size) && near(a.haze, b.haze) &&
           near(a.haze_height, b.haze_height) && near(a.haze_edge, b.haze_edge) && near(a.haze_sample, b.haze_sample) &&
           near3(a.haze_color, b.haze_color) && near3(a.fog_color, b.fog_color) && near(a.fog_density, b.fog_density) &&
           near(a.fog_base, b.fog_base) && near(a.fog_layer, b.fog_layer) && near(a.fog_start, b.fog_start) &&
           near(a.fog_end, b.fog_end) && near(a.fog_max, b.fog_max) && a.fog_from_horizon == b.fog_from_horizon &&
           near3(a.fog_sky_tint, b.fog_sky_tint) && near(a.clouds, b.clouds) && near(a.rain_clouds, b.rain_clouds) &&
           near4(a.cloud_look, b.cloud_look) && near4(a.cloud_transmission, b.cloud_transmission) &&
           near4(a.cloud_sunset, b.cloud_sunset) && near4(a.cloud_day, b.cloud_day) &&
           near4(a.cloud_twilight, b.cloud_twilight) && near4(a.cloud_tint, b.cloud_tint) &&
           near3(a.fill_color, b.fill_color) && near(a.fill_intensity, b.fill_intensity) &&
           near3(a.sky_fill, b.sky_fill);
}

glm::vec3 CompressHdr(glm::vec3 linear, float exposure)
{
    const glm::vec3 hdr = glm::max(linear, 0.0f) * exposure;
    return hdr / (1.0f + 0.6666667f * glm::dot(hdr, kLumaRec709));
}

AerialUniforms ComputeAerial(const SkyState &sky, float camera_height, const std::array<float, 16> &view)
{
    AerialUniforms u;
    for (int i = 0; i < 3; ++i)
        u.u_fxAerial[0][i] =
            std::sqrt(glm::clamp(sky.horizon[i], 0.0f, 1.0f)); // the emulator's colours are gamma encoded
    u.u_fxAerial[0][3] = sky.fog_density;
    u.u_fxAerial[1] = {sky.fog_density * kHazeDensityFactor *
                           std::exp(-std::max(camera_height, 0.0f) / kHazeLayerHeight),
                       1.0f / kHazeLayerHeight, 0.55f, 0.94f};
    u.u_fxAerial[2] = {view[4], view[5], view[6], 0.0f}; // world up (0, 1, 0) in view space
    return u;
}

std::array<float, 2> ComputeAerialFogHaze(float camera_height, float fog_layer)
{
    // (1 + h layer) / (1 + h) is the layer's share alone when h is far above 1.
    if (fog_layer > 0.0f)
        return {1e6f, 1.0f / fog_layer};
    // A sixth of the fx sky's haze: the emulated geometry keeps the game's fog, the layer only lifts it a little off
    // what rises above the eye.
    return {kHazeDensityFactor / 6.0f * std::exp(-std::max(camera_height, 0.0f) / kHazeLayerHeight),
            1.0f / kHazeLayerHeight};
}

std::array<float, 3> AddMist(float density, const std::array<float, 2> &haze, float mist, float mist_layer)
{
    if (mist <= 0.0f)
        return {density, haze[0], haze[1]};
    // The shader's density (1 + x layer) / (1 + x): an even part and a layered one. The two layers become one between
    // them by their shares.
    const float even = density / (1.0f + haze[0]), layered = density - even;
    const float both = layered + mist;
    return {density + mist, both / std::max(even, 1e-9f), (layered * haze[1] + mist / mist_layer) / both};
}

} // namespace storm::fx
