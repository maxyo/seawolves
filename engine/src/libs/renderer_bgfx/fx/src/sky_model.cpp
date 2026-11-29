#include "storm/fx/sky_model.hpp"

#include "storm/fx/color_lut.hpp"

#include <algorithm>
#include <cmath>

namespace storm::fx
{
namespace
{
constexpr float kPi = 3.14159265358979f;
constexpr float kEarthRadius = 6371000.0f;
constexpr float kRayleighDepth = 8228.0f, kMieDepth = 1800.0f, kOzoneHeight = 30000.0f;
constexpr glm::vec3 kRayleigh{5.6e-6f, 1.25e-5f, 2.9e-5f};
constexpr glm::vec3 kOzone{3.426f * 6e-7f, 8.298f * 6e-7f, 0.356f * 6e-7f};
constexpr float kMie = 16e-6f;
constexpr float kLn2 = 0.6931472f;

// The CPU side of fs_fx_sky.sc's fxShellPath, fxThickness and fxOpticalDepth.
float ShellPath(float y, float depth)
{
    const float yr = y * kEarthRadius;
    const float k = depth * (2.0f * kEarthRadius + depth);
    const float root = std::sqrt(yr * yr + k);
    return yr > 0.0f ? k / (yr + root) : root - yr;
}

glm::vec3 Thickness(float y)
{
    const float yr = y * kEarthRadius;
    const float low = kOzoneHeight * (2.0f * kEarthRadius + kOzoneHeight);
    const float high = (kOzoneHeight + kRayleighDepth) * (2.0f * kEarthRadius + kOzoneHeight + kRayleighDepth);
    const float ozone = (high - low) / (std::sqrt(yr * yr + high) + std::sqrt(yr * yr + low));
    return {ShellPath(y, kRayleighDepth), ShellPath(y, kMieDepth), ozone};
}

glm::vec3 OpticalDepth(glm::vec3 t)
{
    return (kRayleigh * t.x + glm::vec3(kMie * t.y) + kOzone * t.z) * (1.0f / kLn2);
}

float MeanTransmission(float d)
{
    return d < 0.01f ? 1.0f - d * 0.5f + d * d / 6.0f : (1.0f - std::exp(-d)) / d;
}

float Smooth(float a, float b, float x)
{
    return glm::smoothstep(a, b, x);
}
} // namespace

namespace
{
// The twilight grade of a sky with a celestial cycle: the low sky towards the sun takes the sunset band's colour, the
// rest a dusky blue that turns rose at the horizon; the upper air keeps a veil of sunlight for a while after the sun
// has left the ground.
glm::vec3 TwilightSky(glm::vec3 sky, glm::vec3 view, glm::vec3 sun, glm::vec3 radiance)
{
    const float dusk = 1.0f - Smooth(0.025f, 0.42f, sun.y);
    if (dusk <= 0.0f)
        return sky;
    const float horizon = 1.0f - Smooth(0.0f, 0.52f, std::fabs(view.y));
    const float along = (view.x * sun.x + view.z * sun.z) / std::max(std::sqrt(sun.x * sun.x + sun.z * sun.z), 0.001f);
    const float sunward = Smooth(-0.42f, 0.92f, along);
    const float last = 1.0f - Smooth(0.015f, 0.19f, sun.y);
    const glm::vec3 band = glm::mix(glm::vec3(1.0f, 0.48f, 0.18f), glm::vec3(1.0f, 0.255f, 0.09f), last);
    const glm::vec3 shade = glm::mix(glm::vec3(0.20f, 0.38f, 0.82f), glm::vec3(0.56f, 0.38f, 0.62f), horizon);
    const glm::vec3 tint = glm::mix(shade, band, horizon * sunward);
    const float peak = std::max(sky.r, std::max(sky.g, sky.b));
    const glm::vec3 graded = glm::mix(sky, peak * tint, dusk * glm::mix(0.58f, 0.92f, horizon));
    const float twilight = last * Smooth(-0.21f, -0.025f, sun.y);
    const glm::vec3 veil = glm::mix(glm::vec3(0.016f, 0.034f, 0.082f), tint * 0.16f, horizon);
    return graded + radiance * veil * twilight;
}
} // namespace

glm::vec4 SkyAtmosphere(const WeatherInput &w, glm::vec3 dir, glm::vec3 light, bool solar)
{
    const glm::vec3 thickness = Thickness(dir.y);
    const float mu = std::max(glm::dot(dir, light), 0.0f);
    const glm::vec3 rayleigh = thickness.x * (0.4f * mu * mu + 1.12f) * kRayleigh;
    const float g = 0.8f - light.y * 0.15f - kMie * 1500.0f;
    const float g2 = g * g;
    const float a = 1.0f / std::sqrt(1.0f + g2 - 2.0f * g * mu);
    const float mie = thickness.y * (0.4f + light.y * 0.1f + kMie * 7000.0f) * (1.0f - g2) * a * a * a * kMie;
    // With a celestial cycle the sun's path approaches the tangent smoothly at sunset instead of crossing the ground.
    glm::vec3 incident = light;
    const bool cycle = w.celestial_cycle && solar;
    if (cycle)
    {
        constexpr float kTangent = 0.06f;
        const float shoulder = std::max(kTangent - std::fabs(light.y), 0.0f);
        incident.y = std::max(light.y, 0.0f) + shoulder * shoulder / (4.0f * kTangent);
    }
    const glm::vec3 to_light = OpticalDepth(Thickness(incident.y));
    const glm::vec3 to_eye = OpticalDepth(thickness);
    const glm::vec3 d = glm::abs(to_light - to_eye) * kLn2;
    const glm::vec3 mean{MeanTransmission(d.x), MeanTransmission(d.y), MeanTransmission(d.z)};
    const glm::vec3 lit = glm::exp2(-glm::min(to_eye, to_light)) * mean * (0.6f + light.y * 0.3f);
    const glm::vec3 night = glm::clamp(w.sky_night * (rayleigh + glm::vec3(mie)) * lit, 0.0f, 100.5f);
    if (!solar)
        return {night, to_light.x};
    glm::vec3 solar_mie{mie};
    if (cycle)
        solar_mie *= glm::mix(glm::vec3(0.82f), glm::vec3(0.30f, 0.13f, 0.055f), 1.0f - Smooth(0.01f, 0.29f, light.y));
    glm::vec3 sky = glm::clamp(w.sky_day * (rayleigh + solar_mie) * lit, 0.0f, 100.5f);
    if (cycle)
        return {TwilightSky(sky, dir, light, w.sky_day), to_light.x};
    const float up = std::max(dir.y, 0.0f);
    const float low = 1.0f - Smooth(0.08f, 0.35f, light.y);
    const float lowest = 1.0f - Smooth(0.025f, 0.10f, light.y);
    const float red = 1.0f - Smooth(0.02f, 0.22f, light.y);
    const float band = 1.0f - Smooth(0.0f, 0.45f, up);
    const float wide = 1.0f - Smooth(0.0f, 0.72f, up);
    const glm::vec2 dh{dir.x, dir.z}, lh{light.x, light.z};
    const float side = Smooth(-0.60f, 0.70f, glm::dot(dh, lh) / std::max(glm::length(dh) * glm::length(lh), 0.0001f));
    const glm::vec3 sunset = std::max(sky.r, std::max(sky.g, sky.b)) *
                             glm::mix(glm::vec3(1.1f, 0.30f, 0.025f), glm::vec3(1.1f, 0.10f, 0.008f), red);
    sky = glm::mix(sky, night, low * (1.0f - side) * glm::mix(0.35f, 0.70f, wide));
    sky = glm::mix(sky, sunset, std::max(low * band * 0.85f, lowest * wide * 0.95f) * glm::mix(0.08f, 1.0f, side));
    return {sky, to_light.x};
}

glm::vec3 SkyBackground(const WeatherInput &w, glm::vec3 dir)
{
    const glm::vec4 solar = w.daylight > 0.0f ? SkyAtmosphere(w, dir, w.sun_dir, true) : glm::vec4(0.0f);
    const glm::vec4 lunar = w.daylight < 1.0f ? SkyAtmosphere(w, dir, w.moon_dir, false) : glm::vec4(0.0f);
    return glm::vec3(glm::mix(lunar, solar, w.daylight));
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
float SixWay(glm::vec3 positive, glm::vec3 negative, glm::vec3 l)
{
    const glm::vec3 r{l.x >= 0.0f ? positive.x : negative.x, l.y >= 0.0f ? positive.y : negative.y,
                      l.z >= 0.0f ? positive.z : negative.z};
    return glm::dot(r, l * l);
}

float ShapeResponse(float response, float peak, float contrast)
{
    const float top = std::max(peak, 0.0001f);
    return top * std::pow(glm::clamp(response / top, 0.0f, 1.0f), glm::clamp(contrast, 0.5f, 2.0f));
}

float Transmission(float opacity, float alignment, float height, float strength, float radius_deg, float solar,
                   bool game_terms)
{
    const float spread = std::max(1.0f - std::cos(glm::radians(glm::clamp(radius_deg, 0.5f, 45.0f))), 0.000001f);
    const float distance = std::max(1.0f - glm::clamp(alignment, -1.0f, 1.0f), 0.0f) / spread;
    const float mask = glm::mix(0.75f, 0.20f, solar) * std::exp2(-4.0f * distance) +
                       glm::mix(1.25f, 3.80f, solar) * std::exp2(-glm::mix(24.0f, 80.0f, solar) * distance);
    const float o = glm::clamp(opacity, 0.0f, 1.0f);
    // Thin edges let the light through; dense clouds keep their own light.
    const float presence = o * (2.0f - o) * (game_terms ? 1.0f - 0.82f * Smooth(0.42f, 0.96f, o) : 1.0f);
    return std::max(strength, 0.0f) * mask * presence * Smooth(-0.02f, 0.02f, height);
}

float BlendTransmission(float response, float transmission)
{
    const float width = transmission * 0.5f;
    const float overlap = std::max(width - std::fabs(response - transmission), 0.0f) / std::max(width, 0.000001f);
    return std::max(response, transmission) + overlap * overlap * width * 0.25f;
}

float Max3(glm::vec3 v)
{
    return std::max(v.r, std::max(v.g, v.b));
}
} // namespace

glm::vec4 CloudShade(const WeatherInput &w, const CloudLayers &layers, glm::vec3 positive, glm::vec3 negative,
                     float opacity, float ambient, glm::vec3 view, glm::vec3 sky)
{
    const glm::vec4 &look = w.cloud_look, &low = w.cloud_sunset, &day = w.cloud_day, &dusk = w.cloud_twilight,
                    &tint = w.cloud_tint, &tr = w.cloud_transmission;
    const glm::vec3 sun = w.sun_dir, source = w.sun_light;
    const bool game_terms = GameCloudTerms(w, layers);
    const float twilight = glm::clamp(look.w, 0.0f, 1.0f);
    const float edge =
        glm::mix(1.0f, glm::clamp(look.z, 0.0f, 4.0f), 1.0f - Smooth(0.20f, 0.95f, glm::clamp(opacity, 0.0f, 1.0f)));
    const float peak = Max3(glm::max(positive, negative));
    const float baked = SixWay(positive, negative, sun);
    float response = ShapeResponse(baked, peak, day.w);
    response =
        BlendTransmission(response, Transmission(opacity, glm::dot(view, sun), sun.y, tr.x, tr.z, 1.0f, game_terms));

    const float sunlight = std::max(day.x, 0.0f) * glm::mix(1.0f, std::max(low.x, 0.0f), twilight);
    const float brightness = Max3(source);
    const glm::vec3 sunset_colour =
        glm::mix(glm::vec3(1.0f, 0.52f, 0.16f), glm::vec3(1.0f, 0.26f, 0.025f), 1.0f - Smooth(0.02f, 0.22f, sun.y)) *
        brightness;
    const glm::vec3 direct = glm::mix(source, glm::mix(source, sunset_colour, twilight), low.z);
    const float base = std::max(negative.g, 0.0f) * std::max(low.y, 0.0f) * Smooth(-0.35f, 1.0f, glm::dot(view, sun)) *
                       Smooth(-0.02f, 0.02f, sun.y) * twilight * (1.0f - Smooth(0.0f, 0.18f, sun.y));
    const glm::vec3 base_colour =
        glm::mix(source, glm::vec3(1.0f, 0.10f, 0.015f) * brightness, glm::clamp(low.z, 0.0f, 1.0f));
    const glm::vec3 sun_radiance = response * direct * sunlight * edge;

    const glm::vec3 luma = kLumaRec709;
    const float sky_luma = glm::dot(glm::max(sky, 0.0f), luma);
    const glm::vec3 sky_hue = glm::max(sky, 0.0f) * (glm::dot(w.fill_color, luma) / std::max(sky_luma, 0.0001f));
    const glm::vec3 ambient_colour =
        glm::mix(w.fill_color, sky_hue, glm::clamp(day.z, 0.0f, 1.0f) * Smooth(0.0f, 0.01f, sky_luma));
    const float strength = layers.ambient_strength * std::max(day.y, 0.0f) * CloudFill(w, sky_luma, game_terms);
    glm::vec3 radiance = sun_radiance + ambient * ambient_colour * strength;

    if (const float sun_luma = glm::dot(glm::max(sun_radiance, 0.0f), luma); sun_luma > 0.00001f)
    {
        const float total = glm::dot(glm::max(radiance, 0.0f), luma);
        const float share = glm::clamp(sun_luma / std::max(total, 0.00001f), 0.0f, 1.0f);
        const float lit = glm::clamp(baked / std::max(peak, 0.0001f), 0.0f, 1.0f);
        radiance = glm::mix(radiance, sun_radiance * (total / sun_luma),
                            glm::clamp(low.w, 0.0f, 1.0f) * lit * share * twilight);
    }
    radiance += base * base_colour * sunlight * edge;

    const float across = std::sqrt(std::max(sun.x * sun.x + sun.z * sun.z, 0.000001f));
    const float towards = (view.x * sun.x + view.z * sun.z) / across;
    const float side = std::sin(glm::radians(glm::clamp(dusk.y, 15.0f, 180.0f) * 0.5f));
    const float away = (1.0f - Smooth(-side, side, towards)) * twilight * glm::clamp(dusk.x, 0.0f, 1.0f);
    glm::vec3 dim = glm::clamp(glm::vec3(tint), 0.0f, 1.0f);
    dim *= std::min(glm::dot(glm::max(ambient_colour, 0.0f), luma), sky_luma) * std::max(dusk.z, 0.0f) /
           std::max(glm::dot(dim, luma), 0.0001f);
    radiance = glm::mix(radiance, ambient * dim * strength, away);
    radiance = glm::mix(radiance, sky * opacity, 0.25f * away * (1.0f - Smooth(0.0f, 0.18f, std::fabs(view.y))));

    if (Max3(w.moon_light) > 0.0f)
    {
        float lunar = ShapeResponse(SixWay(positive, negative, w.moon_dir), peak, day.w);
        lunar = BlendTransmission(
            lunar, Transmission(opacity, glm::dot(view, w.moon_dir), w.moon_dir.y, tr.y, tr.w, 0.0f, game_terms));
        radiance += lunar * w.moon_light * edge * std::max(tint.w, 0.0f);
    }
    return {radiance * std::max(look.x, 0.0f), opacity};
}

glm::vec3 SkyUnderRain(const WeatherInput &w, const CloudLayers &layers, glm::vec3 dir)
{
    const CloudMeans &rain = layers.rain.means;
    const glm::vec3 sky = SkyBackground(w, dir);
    if (w.rain_clouds <= 0.0f || rain.opacity <= 0.0f)
        return sky;
    const glm::vec3 deck = glm::vec3(CloudShade(w, layers, rain.positive, rain.negative, 1.0f, rain.ambient, dir, sky));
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
        m.opacity *= cover;
    return m;
}

// The layer along `dir`: an opaque cloud (the thin edges' extra light and the light through them are a small share
// of a layer's texels) over the share of the sky its mean opacity covers.
glm::vec4 ShadeMeans(const WeatherInput &weather, const CloudLayers &layers, const CloudMeans &m, glm::vec3 dir,
                     glm::vec3 sky)
{
    if (m.opacity <= 0.0f)
        return glm::vec4(0.0f);
    const glm::vec4 cloud = CloudShade(weather, layers, m.positive, m.negative, 1.0f, m.ambient, dir, sky);
    return glm::vec4(glm::vec3(cloud) * m.opacity, m.opacity);
}

glm::vec3 Over(glm::vec3 background, glm::vec4 cloud)
{
    return glm::vec3(cloud) + background * (1.0f - cloud.a);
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
    glm::vec3 dome{0.0f};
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
            clear[at] = SkyBackground(weather, taps[at]);
            dome += clear[at] * up_weight[at];
        }
    }
    sky.dome = dome;
    const CloudMeans rain = Shown(layers.rain, 1.0f);
    {
        const CloudMeans base = Shown(layers.base, weather.clouds), upper = Shown(layers.upper, weather.clouds);
        const float shown = glm::clamp(weather.cloud_look.y, 0.0f, 1.0f);
        const float reveal = glm::clamp(weather.rain_clouds, 0.0f, 1.0f);
        glm::vec3 lit_sum{0.0f}, side_sum{0.0f};
        for (size_t at = 0; at < taps.size(); ++at)
        {
            const glm::vec3 background = clear[at], dir = taps[at];
            const glm::vec4 rain_cloud =
                reveal > 0.0f ? ShadeMeans(weather, layers, rain, dir, background) * reveal : glm::vec4(0.0f);
            glm::vec3 result = background;
            if (shown > 0.0f)
            {
                const glm::vec4 lower = ShadeMeans(weather, layers, base, dir, background);
                if (lower.a < 1.0f)
                    result = Over(result, ShadeMeans(weather, layers, upper, dir, background));
                result = glm::mix(background, Over(result, lower), shown);
            }
            const glm::vec3 radiance = glm::max(Over(result, rain_cloud), 0.0f);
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
                mean += SkyBackground(weather, glm::normalize(d));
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
                                   glm::normalize(glm::vec3(std::cos(angle), weather.haze_sample, std::sin(angle))))
                : weather.haze_color;
    }
    const float haze = SkyHazeAmount(weather, 0.0f);
    glm::vec3 sum{0.0f};
    for (int i = 0; i < kAzimuths; ++i)
    {
        const float angle = 2.0f * kPi * (static_cast<float>(i) + 0.5f) / static_cast<float>(kAzimuths);
        const glm::vec3 dir{std::cos(angle), 0.0f, std::sin(angle)};
        // Between two of the band's colours, as the drawn sky takes them.
        const float at = (static_cast<float>(i) + 0.5f) * static_cast<float>(kHazeAzimuths) / kAzimuths;
        const int k = static_cast<int>(at);
        const glm::vec3 band = glm::mix(sky.haze[size_t(k)], sky.haze[size_t((k + 1) % kHazeAzimuths)], at - float(k));
        sum += glm::mix(SkyUnderRain(weather, layers, dir), band, haze);
    }
    sky.horizon = CompressHdr(sum / static_cast<float>(kAzimuths), weather.exposure);
    return sky;
}

bool SkyStill(const WeatherInput &a, const WeatherInput &b)
{
    const float turn = std::cos(glm::radians(kSkyStepDegrees));
    if (glm::dot(a.sun_dir, b.sun_dir) < turn || glm::dot(a.moon_dir, b.moon_dir) < turn ||
        a.celestial_cycle != b.celestial_cycle || a.haze_from_sky != b.haze_from_sky)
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
           near(a.fog_end, b.fog_end) && near(a.fog_max, b.fog_max) && near3(a.fog_sky_tint, b.fog_sky_tint) &&
           near(a.clouds, b.clouds) && near(a.rain_clouds, b.rain_clouds) && near4(a.cloud_look, b.cloud_look) &&
           near4(a.cloud_transmission, b.cloud_transmission) && near4(a.cloud_sunset, b.cloud_sunset) &&
           near4(a.cloud_day, b.cloud_day) && near4(a.cloud_twilight, b.cloud_twilight) &&
           near4(a.cloud_tint, b.cloud_tint) && near3(a.fill_color, b.fill_color) &&
           near(a.fill_intensity, b.fill_intensity) && near3(a.sky_fill, b.sky_fill);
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

} // namespace storm::fx
