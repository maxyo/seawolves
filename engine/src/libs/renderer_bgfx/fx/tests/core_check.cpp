// Unit checks for the CPU side of the fx package: grading LUTs, tone curve,
// the sky model, lighting and point-light selection, the shadow cascade and the
// explicit handling of unsupported settings. No GPU is needed.
#include "storm/fx/ao_volume.hpp"
#include "../../tests/check.hpp"
#include "storm/fx/bakes.hpp"
#include "storm/fx/cpu_admission.hpp"
#include "storm/fx/place_probes.hpp"
#include "storm/fx/cutout.hpp"
#include "storm/fx/capabilities.hpp"
#include "storm/fx/lamp_shadows.hpp"
#include "storm/fx/halo_shape.hpp"
#include "storm/fx/interior_light.hpp"
#include "storm/fx/sun_fit.hpp"
#include "storm/fx/town_light.hpp"
#include "storm/fx/visibility.hpp"
#include "storm/fx/color_lut.hpp"
#include "storm/fx/light_set.hpp"
#include "storm/fx/lighting_model.hpp"
#include "storm/render/log.hpp"
#include <spdlog/sinks/callback_sink.h>
#include "storm/fx/relief_model.hpp"
#include "storm/fx/gloss_map.hpp"
#include "storm/fx/height_map.hpp"
#include "storm/fx/normal_map.hpp"
#include "storm/fx/parallax_exclusions.hpp"
#include "storm/fx/parallax_trust.hpp"
#include "storm/fx/relief_store.hpp"
#include "storm/fx/upscale.hpp"
#include "storm/fx/settings.hpp"
#include "storm/fx/skin_tone.hpp"
#include "storm/fx/shadow_model.hpp"
#include "storm/fx/cloud_cubes.hpp"
#include "storm/fx/cloud_shade.hpp"
#include "storm/fx/sky_model.hpp"
#include "shader_scalars.hpp"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstdio>
#include <optional>
#include <limits>
#include <map>
#include <mutex>
#include <thread>
#include <set>
#include <vector>

using namespace storm::fx;

namespace shader
{
#include "../shaders/include/fx_camera_range.sh"
} // namespace shader

namespace
{
float Max3Of(glm::vec3 v)
{
    return std::max({v.x, v.y, v.z});
}

bool Near(float a, float b, float eps)
{
    return std::fabs(a - b) <= eps;
}

// A light brighter than the scene picture's 8 bits hold comes back out of it for a game's camera with its hue.
void CheckCameraRange()
{
    // The picture holds what the camera's table takes, no more and no less.
    CHECK(Near(std::log2(static_cast<float>(FX_CAMERA_WHITE)), kAcesLutLog2Max, 1e-5f));
    AcesCamera camera;
    camera.by_luminance = true;
    const auto held = [](glm::vec3 light) {
        const glm::vec3 c = glm::sqrt(light * shader::fxCameraCompress(Max3Of(light)));
        const glm::vec3 bytes = glm::round(glm::min(c, glm::vec3(1.0f)) * 255.0f) / 255.0f;
        const glm::vec3 back = bytes * bytes;
        return back * shader::fxCameraExpand(Max3Of(back));
    };
    // Sunlit pale sand, a white wall, red cloth, a lamp's flame, a dim leaf; the display's difference, gamma encoded.
    for (const glm::vec3 light :
         {glm::vec3{3.8f, 2.9f, 1.8f}, glm::vec3{4.6f, 4.5f, 4.2f}, glm::vec3{2.2f, 0.25f, 0.2f},
          glm::vec3{12.0f, 5.0f, 1.2f}, glm::vec3{0.06f, 0.1f, 0.02f}})
    {
        const glm::vec3 seen = glm::pow(AcesCameraTransform(held(light), camera), glm::vec3(1.0f / 2.2f));
        const glm::vec3 meant = glm::pow(AcesCameraTransform(light, camera), glm::vec3(1.0f / 2.2f));
        CHECK(Max3Of(glm::abs(seen - meant)) < 3.0f / 255.0f);
    }
}

// The shader's own helper on the CPU, over GLM's GLSL types and functions.
namespace PomGeometry
{
using glm::cross, glm::dot, glm::inversesqrt, glm::vec2, glm::vec3;
vec3 vec3_splat(float x) // bgfx's shader macro
{
    return vec3(x);
}
#include "../shaders/include/fx_parallax_geometry.sh"
} // namespace PomGeometry

void CheckParallaxGeometry()
{
    using namespace PomGeometry;
    // A masonry triangle of the game whose smooth corner normals face away at a visible joint, although its
    // geometric plane faces the eye: the parallax frame follows the plane.
    const vec3 a{43.6957321f, 3.0451393f, 74.9864655f};
    const vec3 b{43.6957321f, 3.5463767f, 74.9864655f};
    const vec3 c{39.4454117f, 3.5463767f, 74.9864578f};
    const vec3 V = glm::normalize(vec3{35.8f, 4.71787f, 76.35f} - vec3{43.3298306f, 3.4979782f, 74.9864648f});
    const vec3 smooth = glm::normalize(vec3{0.29348446f, 0.0f, 0.95596385f});
    const vec3 dx = b - a, dy = c - a;
    const vec2 dux{-0.0466593206f, 0.0f}, duy{-0.0466592908f, 0.3765614331f};
    CHECK(dot(smooth, V) < -0.11f); // the smooth normal faces away: a gate on it would drop the relief here
    const auto f = fxParallaxFrame(dx, dy, dux, duy, V);
    CHECK(dot(f.normal, V) > 0.17f && dot(f.normal, V) < 0.18f);
    CHECK(Near(dot(f.gu, dx), dux[0], 1e-6f) && Near(dot(f.gu, dy), duy[0], 1e-6f));
    CHECK(Near(dot(f.gv, dx), dux[1], 1e-6f) && Near(dot(f.gv, dy), duy[1], 1e-6f));
    CHECK(std::fabs(dot(f.normal, f.gu)) < 1e-6f && std::fabs(dot(f.normal, f.gv)) < 1e-6f);
    const auto reversed = fxParallaxFrame(dy, dx, duy, dux, V);
    const auto back = fxParallaxFrame(dx, dy, dux, duy, -V);
    const auto mirror = fxParallaxFrame(dx, dy, {-dux[0], dux[1]}, {-duy[0], duy[1]}, V);
    for (int i = 0; i < 3; ++i)
    {
        CHECK(Near(reversed.normal[i], f.normal[i], 1e-6f) && Near(reversed.gu[i], f.gu[i], 1e-6f) &&
              Near(reversed.gv[i], f.gv[i], 1e-6f));
        CHECK(Near(back.normal[i], -f.normal[i], 1e-6f) && Near(back.gu[i], f.gu[i], 1e-6f) &&
              Near(back.gv[i], f.gv[i], 1e-6f));
        CHECK(Near(mirror.gu[i], -f.gu[i], 1e-6f) && Near(mirror.gv[i], f.gv[i], 1e-6f));
    }
    // Flat normals: the orthogonal frame is unchanged. Collapsed/collinear derivatives disable POM.
    const auto flat = fxParallaxFrame({2, 0, 0}, {0, 4, 0}, {1, 0}, {0, 1}, {0, 0, 1});
    CHECK(flat.gu == (vec3{0.5f, 0, 0}) && flat.gv == (vec3{0, 0.25f, 0}) && flat.normal == (vec3{0, 0, 1}));
    for (const auto d : {vec3{0, 0, 0}, dx})
    {
        const auto empty = fxParallaxFrame(dx, d, dux, duy, V);
        CHECK(empty.gu == vec3_splat(0) && empty.gv == vec3_splat(0) && empty.normal == vec3_splat(0));
    }
}

float Chroma(glm::vec3 c)
{
    return std::max({c[0], c[1], c[2]}) - std::min({c[0], c[1], c[2]});
}

void CheckSettings()
{
    const Settings original = Settings::FromPreset(QualityPreset::Low);
    CHECK(original.PostIsIdentity());
    CHECK(!original.sea_soft_edges && original.sea_specular); // the glint is the sun's or moon's glare on the sea
    CHECK(original.lighting_flags == kLightingAerial);        // the fog's far haze only: no lighting effect
    const Settings medium = Settings::FromPreset(QualityPreset::Medium);
    const Settings high = Settings::FromPreset(QualityPreset::High);
    CHECK(original.far_lod_pixels >= medium.far_lod_pixels && medium.far_lod_pixels >= high.far_lod_pixels);
    CHECK(!medium.PostIsIdentity() && !high.PostIsIdentity());
    // The depth behind the water (the look's opacity) from Medium up, without Medium's soft edges; Low captures none.
    CHECK(!original.sea_depth && medium.sea_depth && high.sea_depth && !medium.sea_soft_edges);
    // The shore's swash (its passes and target) from Medium up, like the ships' foam.
    CHECK(!original.sea_swash && medium.sea_swash && high.sea_swash);
    // FSR 1 on every preset, by an internal scene height; «Низкая» otherwise the original look.
    CHECK(original.sharpen && medium.sharpen && high.sharpen);
    // Monotonic: a higher preset never renders the scene smaller («Низкая» is the fastest).
    CHECK(original.render_height > 0 && original.render_height <= medium.render_height &&
          medium.render_height <= high.render_height);
    // On a 3200x1440 panel and on a 1080-line phone all three scale; 720 lines none.
    CHECK(RenderScale(original.render_height, 1440) == 0.625f && RenderScale(medium.render_height, 1440) < 0.7f &&
          RenderScale(high.render_height, 1440) < 0.7f);
    CHECK(RenderScale(original.render_height, 1080) < 0.85f && RenderScale(medium.render_height, 1080) < 1.0f &&
          RenderScale(high.render_height, 1080) < 1.0f);
    CHECK(RenderScale(original.render_height, 720) == 1.0f && RenderScale(medium.render_height, 720) == 1.0f &&
          RenderScale(high.render_height, 720) == 1.0f);
    CHECK(RenderScale(900, 2160) == 0.5f && RenderScale(0, 2160) == 1.0f); // never below FSR 1's range
    // MSAA is the primary anti-aliasing of the presets; SMAA is left to the player. Optional looks stay off.
    CHECK(medium.msaa == 2 && high.msaa == 2 && !medium.smaa && !high.smaa && original.msaa == 1);
    CHECK(original.anisotropy == 1 && medium.anisotropy > 1 && medium.anisotropy <= high.anisotropy);
    CHECK(medium.dither && !original.dither);
    // The sun's glint from «Средняя», soft edges at «Высокая»; the wave field 2 x 64², 3 x 64², 3 x 128².
    CHECK(!medium.sea_soft_edges && high.sea_soft_edges);
    CHECK(original.sea_cascades == 2 && original.sea_cascade_size == 64);
    CHECK(medium.sea_cascades == 3 && medium.sea_cascade_size == 64);
    CHECK(high.sea_cascades == 3 && high.sea_cascade_size == 128);
    // The sky / ground ambient from «Средняя»; linear light in no preset (the game's lights and bakes add in gamma).
    CHECK((medium.lighting_flags & kLightingHemisphere) && (high.lighting_flags & kLightingHemisphere));
    CHECK(!(medium.lighting_flags & kLightingLinear) && !(high.lighting_flags & kLightingLinear));
    // The hulls' wakes: Средняя and Высокая, never Низкая.
    CHECK(medium.sea_wakes && high.sea_wakes && !original.sea_wakes);
    // Water reflections: the cube alone on «Низкая», no more on «Средняя» than on «Высокая», the whole scene's mirror
    // in no preset until a phone's measurement says otherwise.
    CHECK(original.sea_reflections == SeaReflections::Cube);
    CHECK(medium.sea_reflections <= high.sea_reflections);
    CHECK(high.sea_reflections == SeaReflections::High);
    // Gloss maps on «Высокая» only for now (their cost on «Средняя» waits for phone numbers).
    CHECK((medium.lighting_flags & kLightingPerPixel) && !(medium.lighting_flags & kLightingSpecular) &&
          !medium.gloss && high.gloss && !original.gloss);
    CHECK(medium.shadows == ShadowQuality::Low && high.shadows == ShadowQuality::Soft &&
          original.shadows == ShadowQuality::Off);
    // Each extra is off on «Низкая» (the original look) and grows from «Средняя» to «Высокая».
    CHECK(original.ao_volume == 0 && medium.ao_volume > 0 && medium.ao_volume <= high.ao_volume);
    CHECK(original.lamp_shadows == 0 && medium.lamp_shadows > 0 && medium.lamp_shadows <= high.lamp_shadows);
    CHECK(original.wet_surfaces == 0 && medium.wet_surfaces > 0 && medium.wet_surfaces <= high.wet_surfaces);
    CHECK(original.wet_force < 0.0f && medium.wet_force < 0.0f && high.wet_force < 0.0f); // the rain decides
    CHECK(!original.town_light && medium.town_light && high.town_light); // Низкая keeps the game's town lightmaps
    CHECK(!medium.lamp_soft && high.lamp_soft);
    CHECK(medium.lamp_per_pixel <= high.lamp_per_pixel && medium.lamp_filtered <= high.lamp_filtered);
    CHECK(original.lamp_moving == 0 && medium.lamp_moving > 0 && medium.lamp_moving <= high.lamp_moving);
    // «Средняя»: the cheap looks (tone curve, the grade of the place and hour, rim light) under the restrained
    // Caribbean grade, and the sun shafts at a quarter of the scene with fewer taps; «Высокая» adds the sun glare and
    // draws the shafts at half the scene. «Низкая» has none of them; the fog's far haze is on every preset.
    for (const Settings *preset : {&medium, &high})
        CHECK(preset->tonemap && preset->scene_grading && preset->grade == GradePreset::Caribbean &&
              (preset->lighting_flags & kLightingRim) && (preset->lighting_flags & kLightingAerial) &&
              preset->sun_shafts);
    CHECK(!medium.lens_flare && high.lens_flare);
    CHECK(medium.sun_shaft_divisor > high.sun_shaft_divisor && medium.sun_shaft_samples < high.sun_shaft_samples);
    CHECK(!original.tonemap && !original.scene_grading && !original.lens_flare && !original.sun_shafts);
    Settings graded = original;
    graded.grade = GradePreset::Caribbean;
    CHECK(!graded.PostIsIdentity());
    graded.grade_strength = 0.0f;
    CHECK(graded.PostIsIdentity());
    // A game's warmth or saturation grades the picture on any preset, over the preset's grade.
    for (const auto set :
         {+[](Settings &s) { s.grade_temperature = 0.3f; }, +[](Settings &s) { s.grade_saturation = 0.5f; }})
    {
        Settings player = original;
        set(player);
        CHECK(!player.PostIsIdentity());
        CHECK(!PlayerGrade(player).IsIdentity());
    }
    Settings warm = medium;
    warm.grade_temperature = 0.5f;
    const glm::vec3 grey{0.5f, 0.5f, 0.5f};
    const glm::vec3 warmer = PlayerGrade(warm).Apply(grey), plain = PlayerGrade(medium).Apply(grey);
    CHECK(warmer.r - warmer.b > plain.r - plain.b);
    Settings grey_out = medium;
    grey_out.grade_saturation = 0.0f;
    const glm::vec3 red = PlayerGrade(grey_out).Apply({0.8f, 0.2f, 0.2f});
    CHECK((Near(red.r, red.g, 0.01f) && Near(red.g, red.b, 0.01f)));
    // Its tone: light, contrast about mid grey, then the output ramp gain * x^(1 / gamma) + offset, over any preset.
    CHECK(PlayerGrade(original).IsIdentity());
    const auto tone = [&](auto set) {
        Settings player = original;
        set(player);
        CHECK(!player.PostIsIdentity());
        return PlayerGrade(player).Apply(glm::vec3{0.25f}).r;
    };
    CHECK(Near(tone([](Settings &s) { s.grade_gamma = 2.0f; }), 0.5f, 1e-3f));
    CHECK(Near(tone([](Settings &s) { s.grade_gain = 1.2f; }), 0.3f, 1e-3f));
    CHECK(Near(tone([](Settings &s) { s.grade_offset = -0.1f; }), 0.15f, 1e-3f));
    CHECK(tone([](Settings &s) { s.grade_exposure = 1.0f; }) > 0.3f);
    CHECK(tone([](Settings &s) { s.grade_contrast = 1.2f; }) < 0.25f);
    Settings ramp = original;
    ramp.grade_gain = 1.25f;
    ramp.grade_offset = -0.2f;
    CHECK(Near(PlayerGrade(ramp).Apply(glm::vec3{1.0f}).r, 1.0f, 1e-3f)); // held to 0..1 at the end only
}

void CheckLut()
{
    // Identity: every texel is its own coordinate, and the trilinear fetch returns the input.
    const int n = kDefaultLutSize;
    const std::vector<uint8_t> identity = BuildLutRgba8(ColorGrade::Preset(GradePreset::Original), n);
    CHECK(identity.size() == static_cast<size_t>(n) * n * n * 4);
    bool exact = true;
    for (int b = 0; b < n; ++b)
        for (int g = 0; g < n; ++g)
            for (int r = 0; r < n; ++r)
            {
                const uint8_t *t = &identity[((static_cast<size_t>(b) * n + g) * n + r) * 4];
                const auto expect = [](int i) { return static_cast<int>(std::lround(i * 255.0f / (n - 1))); };
                exact = exact && t[0] == expect(r) && t[1] == expect(g) && t[2] == expect(b) && t[3] == 255;
            }
    CHECK(exact);
    for (float v : {0.0f, 0.1f, 0.37f, 0.5f, 0.93f, 1.0f})
    {
        const auto out = SampleLut(identity, n, {v, 1.0f - v, 0.5f * v});
        CHECK(Near(out[0], v, 0.003f) && Near(out[1], 1.0f - v, 0.003f) && Near(out[2], 0.5f * v, 0.003f));
    }

    const ColorGrade caribbean = ColorGrade::Preset(GradePreset::Caribbean);
    const ColorGrade overcast = ColorGrade::Preset(GradePreset::Overcast);
    CHECK(ColorGrade{}.IsIdentity() && !caribbean.IsIdentity() && !overcast.IsIdentity());

    // Black and white stay (nearly) black and white, greys stay monotonic.
    for (const ColorGrade &grade : {caribbean, overcast})
    {
        CHECK(grade.Apply({0.0f, 0.0f, 0.0f})[1] < 0.03f);
        CHECK(grade.Apply({1.0f, 1.0f, 1.0f})[1] > 0.93f);
        float previous = -1.0f;
        for (int i = 0; i <= 64; ++i)
        {
            const float v = static_cast<float>(i) / 64.0f;
            const auto out = grade.Apply({v, v, v});
            const float luma = glm::dot(out, kLumaRec709);
            CHECK(luma >= previous - 1e-4f);
            previous = luma;
            CHECK(glm::all(glm::greaterThanEqual(out, glm::vec3{0.0f})) &&
                  glm::all(glm::lessThanEqual(out, glm::vec3{1.0f})));
        }
    }
    // «Карибы» is warmer and more saturated, «Пасмурно» cooler and less saturated.
    const glm::vec3 sea{0.20f, 0.45f, 0.60f}, grey{0.5f, 0.5f, 0.5f};
    CHECK(Chroma(caribbean.Apply(sea)) > Chroma(sea) * 1.08f);
    CHECK(Chroma(overcast.Apply(sea)) < Chroma(sea) * 0.85f);
    CHECK(caribbean.Apply(grey)[0] > caribbean.Apply(grey)[2] + 0.02f);
    CHECK(overcast.Apply(grey)[2] > overcast.Apply(grey)[0] + 0.02f);
    // Neither preset changes mid-grey brightness by much.
    CHECK(Near(caribbean.Apply(grey)[1], 0.5f, 0.05f) && Near(overcast.Apply(grey)[1], 0.5f, 0.06f));
    // Interpolation: the end points are the presets, the middle is in between.
    const ColorGrade half = ColorGrade::Lerp(ColorGrade{}, caribbean, 0.5f);
    CHECK(Near(half.saturation, 0.5f * (1.0f + caribbean.saturation), 1e-6f));
    CHECK(ColorGrade::Lerp(ColorGrade{}, caribbean, 0.0f).IsIdentity());
    // A LUT of another size has the right number of texels.
    CHECK(BuildLutRgba8(caribbean, 16).size() == 16u * 16u * 16u * 4u);
}

void CheckToneCurve()
{
    // Mid grey keeps its brightness, the curve is monotonic and stays inside 0..1.
    const float grey = std::sqrt(0.18f);
    CHECK(Near(TonemapTransfer(grey), grey, 0.004f));
    float previous = -1.0f;
    for (int i = 0; i <= 100; ++i)
    {
        const float v = TonemapTransfer(static_cast<float>(i) / 100.0f);
        CHECK(v >= previous && v >= 0.0f && v <= 1.0f);
        previous = v;
    }
    // AgX shape: slightly darker shadows, white rolled off instead of clipped (the full curve takes it to about
    // 0.87, the default strength keeps it above 0.9).
    CHECK(TonemapTransfer(0.2f) < 0.2f);
    CHECK(TonemapTransfer(1.0f) > 0.85f && TonemapTransfer(1.0f) < 0.9f);
    CHECK(TonemapTransfer(1.0f, 1.0f, Settings{}.tonemap_strength) > 0.9f);
    // At the default strength shadows are only mildly deepened.
    const Settings defaults;
    CHECK(TonemapTransfer(0.1f, 1.0f, defaults.tonemap_strength) > 0.055f);
    CHECK(Near(TonemapTransfer(0.37f, 1.0f, 0.0f), 0.37f, 1e-5f));
    CHECK(Near(ExpandLdr(1.0f), 3.0f, 1e-4f) && Near(ExpandLdr(0.0f), 0.0f, 1e-6f));
}

void CheckSky()
{
    // The clear air at the engine's own radiances, the sun's haze tinted by its height (the noon values are the
    // model's own output, pinned so a change to it shows here).
    const auto unit = [](glm::vec3 v) { return glm::normalize(v); };
    const auto near3 = [](glm::vec3 a, glm::vec3 b) {
        return glm::all(glm::lessThanEqual(glm::abs(a - b), 0.01f * b + 1e-6f));
    };
    WeatherInput w;
    const glm::vec3 noon = unit({0.3f, 0.95f, 0.0f});
    CHECK(near3(glm::vec3(SkyAtmosphere(w, {0.0f, 1.0f, 0.0f}, noon, true)), {0.27324f, 0.37662f, 0.61212f}));
    CHECK(near3(glm::vec3(SkyAtmosphere(w, {-1.0f, 0.0f, 0.0f}, noon, true)), {0.91018f, 1.09759f, 1.26763f}));
    // A sun at 3 degrees grades the sky into a twilight: the horizon away from the sun rose (red and blue over green)
    // and the zenith a deeper blue.
    const glm::vec3 setting = unit({1.0f, 0.05f, 0.0f});
    const glm::vec3 away = SkyAtmosphere(w, unit({-1.0f, 0.04f, 0.0f}), setting, true);
    CHECK((away.r > away.g && away.b > away.g));
    CHECK(near3(away, {0.31100f, 0.19279f, 0.29450f}));
    const glm::vec3 zenith = SkyAtmosphere(w, {0.0f, 1.0f, 0.0f}, setting, true);
    CHECK(zenith.b > 1.5f * zenith.r);
    CHECK(near3(zenith, {0.05364f, 0.10368f, 0.21852f}));
    // The night's sky about the moon, and the extinction towards it.
    const glm::vec4 night = SkyAtmosphere(w, {0.0f, 1.0f, 0.0f}, unit({0.0f, 0.5f, -1.0f}), false);
    CHECK(near3(glm::vec3(night), {0.00041271f, 0.00148464f, 0.00353559f}));
    CHECK(Near(night.w, 0.204170f, 0.002f));
    // The daylight blends the sky about the sun into the one about the moon.
    w.sun_dir = noon;
    w.moon_dir = unit({0.0f, 0.5f, -1.0f});
    w.daylight = 0.25f;
    CHECK(near3(ClearSkyRadiance(w, {0.0f, 1.0f, 0.0f}), 0.25f * glm::vec3(0.27324f, 0.37662f, 0.61212f) +
                                                             0.75f * glm::vec3(0.00041271f, 0.00148464f, 0.00353559f)));
    // The haze band: Caribbean Legend's 8.65 degrees, half way up it a little more than half.
    w.haze = 1.0f;
    w.haze_height = std::sin(glm::radians(8.65f));
    CHECK(Near(SkyHazeAmount(w, std::sin(glm::radians(4.0f))), 0.554187f, 1e-4f));
    CHECK(SkyHazeAmount(w, 0.0f) == 1.0f && SkyHazeAmount(w, 0.2f) == 0.0f);

    // The state: night by the daylight, the horizon on the display's scale, the dome bluer than the horizon by day.
    WeatherInput day;
    day.sun_dir = noon;
    const SkyState sky = ComputeSky(day, CloudLayers{.ambient_strength = kGeneratedCloudAmbient});
    CHECK(sky.night == 0.0f && glm::all(glm::lessThan(sky.horizon, glm::vec3(1.0f))));
    CHECK(sky.dome.b / sky.dome.r > sky.horizon.b / sky.horizon.r);
    // The fog's haze round the horizon at a rising sun: its terms scale the device's fog colour (gamma 2, the
    // horizon's root) into the drawn horizon's colour round it (fx_aerial.sh fxHazeColour), within the quadratic fit's
    // reach of the peak toward the sun.
    WeatherInput dawn;
    dawn.sun_dir = unit({-0.94f, 0.002f, -0.34f});
    dawn.fog_from_horizon = true;
    const SkyState rising = ComputeSky(dawn, CloudLayers{.ambient_strength = kGeneratedCloudAmbient});
    const glm::vec2 to_sun = glm::normalize(glm::vec2(dawn.sun_dir.x, dawn.sun_dir.z));
    for (const float c : {-1.0f, -0.5f, 0.0f, 0.5f, 0.9f})
    {
        const glm::vec2 bearing = c * to_sun + std::sqrt(1.0f - c * c) * glm::vec2(-to_sun.y, to_sun.x);
        const glm::vec3 level{bearing.x, 0.0f, bearing.y};
        const glm::vec3 drawn = glm::sqrt(CompressHdr(ClearSkyRadiance(dawn, level), dawn.exposure));
        const glm::vec3 ratio = glm::vec3(1.0f) + glm::vec3(rising.haze_terms[0]) +
                                c * (glm::vec3(rising.haze_terms[1]) + c * glm::vec3(rising.haze_terms[2]));
        const glm::vec3 haze = glm::sqrt(rising.horizon) * ratio;
        CHECK(glm::all(glm::lessThanEqual(glm::abs(haze - drawn), 0.07f * drawn + 0.002f)));
    }
    // The light the sky gives a face looking up: the cosine-weighted mean of the atmosphere above the horizon (a fine
    // sum of ClearSkyRadiance here).
    glm::vec3 up{0.0f};
    constexpr int kSteps = 96;
    for (int k = 0; k < kSteps; ++k)
        for (int i = 0; i < kSteps; ++i)
        {
            const float u = (k + 0.5f) / kSteps, angle = 6.2831853f * (i + 0.5f) / kSteps;
            const float r = std::sqrt(u);
            up += ClearSkyRadiance(day, {r * std::cos(angle), std::sqrt(1.0f - u), r * std::sin(angle)});
        }
    up /= float(kSteps * kSteps);
    for (int i = 0; i < 3; ++i)
        CHECK(Near(sky.dome[i], up[i], 0.02f * up[i]));
    // A face turned sideways (by its azimuth's mean): (1 / pi) times the sky above weighted by sin(theta) / pi.
    glm::vec3 side{0.0f};
    for (int k = 0; k < kSteps; ++k)
        for (int i = 0; i < kSteps; ++i)
        {
            const float theta = 1.5707963f * (k + 0.5f) / kSteps, angle = 6.2831853f * (i + 0.5f) / kSteps;
            const glm::vec3 d{std::sin(theta) * std::cos(angle), std::cos(theta), std::sin(theta) * std::sin(angle)};
            side += ClearSkyRadiance(day, d) * (std::sin(theta) * std::sin(theta) / 3.1415927f);
        }
    side *= (1.5707963f / kSteps) * (6.2831853f / kSteps) / 3.1415927f;
    for (int i = 0; i < 3; ++i)
        CHECK(Near(sky.side[i], side[i], 0.03f * side[i]));
    // The sky is computed anew once the sun has moved by a step or any other input by a visible share, not before.
    {
        const auto turned = [&](float degrees) {
            WeatherInput w2 = day;
            const float a = glm::radians(degrees);
            w2.sun_dir = glm::normalize(day.sun_dir * std::cos(a) + glm::vec3(0.0f, 0.0f, 1.0f) * std::sin(a));
            return w2;
        };
        CHECK(SkyStill(day, turned(0.5f * kSkyStepDegrees)));
        CHECK(!SkyStill(day, turned(2.0f * kSkyStepDegrees)));
        WeatherInput filled = day;
        filled.sky_fill = glm::vec3(4.0f * (1.0f + 2.0f * kSkyStep));
        WeatherInput base = day;
        base.sky_fill = glm::vec3(4.0f);
        CHECK(!SkyStill(base, filled));
        filled.sky_fill = glm::vec3(4.0f * (1.0f + 0.5f * kSkyStep));
        CHECK(SkyStill(base, filled));
        WeatherInput turning = day;
        turning.cloud_turn = {1.0f, 2.0f, 3.0f};
        CHECK(SkyStill(day, turning));
    }
    // With Caribbean Legend 2.0's cloud terms (a game's own cloud files, lit by its hours) the fill reaches a cloud
    // weakened by the square root of the sky's luminance behind it; else it reaches it whole.
    {
        WeatherInput lit = day;
        lit.cloud_look = {1.0f, 1.0f, 1.0f, 0.0f};
        lit.cloud_day = {0.0f, 1.0f, 0.0f, 1.0f}; // the sky's light alone, untinted
        lit.fill_color = glm::vec3(1.0f);
        lit.fill_intensity = 4.0f;
        CloudLayers files{.ambient_strength = 1.0f, .from_files = true};
        const auto ambient = [&](glm::vec3 sky) {
            return CloudShade(lit, files, glm::vec3(0.0f), glm::vec3(0.0f), 1.0f, 1.0f, {0.0f, 1.0f, 0.0f}, sky,
                              glm::vec3(0.0f))
                .g;
        };
        CHECK(Near(ambient(glm::vec3(0.25f)), 4.0f, 1e-4f));
        lit.sky_fill = glm::vec3(4.0f);
        files.from_files = false; // generated clouds keep the older terms
        CHECK(Near(ambient(glm::vec3(0.25f)), 4.0f, 1e-4f));
        files.from_files = true;
        CHECK(Near(ambient(glm::vec3(0.25f)), 2.0f, 1e-4f));
        CHECK(Near(ambient(glm::vec3(4.0f)), 4.0f, 1e-4f));
    }
    // The light the sky gives is the clear atmosphere's under a rain too.
    WeatherInput rainy = day;
    rainy.rain_clouds = 1.0f;
    rainy.sun_light = glm::vec3(0.4f);
    const SkyState overcast = ComputeSky(rainy, CloudLayers{.ambient_strength = kGeneratedCloudAmbient});
    CHECK(near3(overcast.dome, sky.dome));
    // Without cloud layers a face looking up takes the clear dome; under clouds (Caribbean Legend's irradiance cube
    // holds the full cloud layers) more cover gives a brighter, more neutral light, the clear dome left as it is.
    CHECK(near3(sky.irradiance, sky.dome));
    {
        WeatherInput cloudy = day;
        cloudy.sun_light = glm::vec3(5.0f);
        cloudy.cloud_look = {1.0f, 1.0f, 1.0f, 0.0f};
        cloudy.cloud_day = {1.0f, 1.0f, 1.0f, 1.0f};
        cloudy.fill_color = glm::vec3(1.0f);
        cloudy.fill_intensity = 1.0f;
        CloudLayers layers{.ambient_strength = kGeneratedCloudAmbient};
        layers.base.positive = layers.base.negative = 0;
        layers.base.generated = true;
        layers.base.means = {1.0f, kCumulusPositive, kCumulusNegative,
                             glm::dot(kCumulusPositive + kCumulusNegative, glm::vec3(1.0f / 6.0f))};
        const auto at = [&](float cover) {
            cloudy.clouds = cover;
            return ComputeSky(cloudy, layers);
        };
        const SkyState clear = at(0.0f), half = at(0.5f), full = at(1.0f);
        CHECK(near3(clear.irradiance, clear.dome));
        CHECK(near3(half.dome, clear.dome));
        const auto luma = [](glm::vec3 v) { return glm::dot(v, glm::vec3(0.2126f, 0.7152f, 0.0722f)); };
        CHECK(luma(half.irradiance) > 4.0f * luma(clear.irradiance)); // 3.4 against 0.39 here
        CHECK(luma(full.irradiance) > luma(half.irradiance));
        const float neutral_half = half.irradiance.r / half.irradiance.b;
        const float neutral_clear = clear.irradiance.r / clear.irradiance.b;
        CHECK(neutral_half > 2.0f * neutral_clear); // 0.92 against 0.36 here
    }
    // A layer's means: its opacity and responses over the sky above by solid angle and height, the faces under the
    // horizon left out, +x and +z alike.
    {
        CloudCube cube;
        cube.size = 4;
        cube.radiance_scale = 2.0f;
        cube.a.assign(6 * 16 * 4, 0);
        cube.b.assign(6 * 16 * 4, 0);
        for (size_t t = 0; t < 6 * 16; ++t)
        {
            const bool down = t / 16 == 3 || (t / 16 != 2 && (t % 16) / 4 >= 2); // -y and the sides' lower rows
            cube.a[4 * t + 0] = EncodeResponse(down ? 1.0f : 0.4f);
            cube.a[4 * t + 1] = EncodeResponse(0.2f);
            cube.a[4 * t + 3] = down ? 255 : 51;
            cube.b[4 * t + 3] = 255;
        }
        const CloudMeans m = MeasureCloudMeans(cube, 0.5f, true);
        CHECK(Near(m.opacity, 0.2f, 1e-4f));
        // Where opaque: the responses over the opacity (+x 0.4 and +z 0 levelled to 0.2, over 0.2), times the scale.
        CHECK((Near(m.positive.x, 2.0f, 0.03f) && Near(m.positive.z, m.positive.x, 1e-6f)));
        CHECK(Near(m.positive.y, 2.0f, 0.03f));
        CHECK(Near(m.ambient, 1.0f / 0.2f * 2.0f * 0.5f, 1e-3f));
    }
    day.daylight = 0.0f;
    CHECK(ComputeSky(day, CloudLayers{.ambient_strength = kGeneratedCloudAmbient}).night == 1.0f);
    for (float h : {-1.0f, -0.5f, 0.0f, 0.3f})
    {
        WeatherInput any = day;
        any.daylight = 0.5f;
        any.sun_dir = {0.0f, h, -std::sqrt(1.0f - h * h)};
        any.moon_dir = {0.0f, 1.0f, 0.0f};
        const SkyState state = ComputeSky(any, CloudLayers{.ambient_strength = kGeneratedCloudAmbient});
        for (int i = 0; i < 3; ++i)
            CHECK(std::isfinite(state.dome[i]) && std::isfinite(state.horizon[i]));
    }

    // A drifting generated layer is asked for every period of drift and made a period ahead; its new cubes fade in by
    // the drift over a whole period, so the drawn mix never steps, a making is taken in only once the one before has
    // faded in (the cubes before those are no longer drawn), and a drawn cube strays no farther than a period from
    // where it was made.
    {
        const float period = CloudRemakePeriod(0.35f, kDriftHeight[1]);
        const glm::vec2 drift{12.0f, 9.0f}; // m/s
        constexpr int kBakeFrames = 300;    // five seconds of making
        glm::vec2 shift{0.0f}, asked = shift, taken = shift, made = CloudMadeAhead(shift, drift, period);
        glm::vec2 old_made = made, next_made{0.0f};
        int ready_at = -1, makings = 0;
        bool fading = false;
        float before = 1.0f, largest_step = 0.0f, stray = 0.0f;
        for (int frame = 0; frame < 60 * 600; ++frame)
        {
            shift += drift / 60.0f;
            const float fade = fading ? CloudFadeIn(shift, taken, period) : 1.0f;
            fading = fading && fade < 1.0f;
            if (ready_at >= 0 && frame >= ready_at && !fading)
            {
                old_made = made;
                made = next_made;
                taken = shift;
                fading = true;
                ready_at = -1;
                ++makings;
            }
            else if (ready_at < 0 && CloudRemakeDue(shift, asked, period))
            {
                next_made = CloudMadeAhead(shift, drift, period);
                asked = shift;
                ready_at = frame + kBakeFrames;
            }
            const float now = fading ? CloudFadeIn(shift, taken, period) : 1.0f;
            // The old cubes' weight 1 - now: across a take-in it goes on from the new cubes' 1 before.
            largest_step = std::max(largest_step, std::abs((fading ? now : 1.0f) - (frame == 0 ? 1.0f : before)) *
                                                      (fading && now < 0.01f ? 0.0f : 1.0f));
            before = now;
            stray = std::max(stray, glm::length(shift - made));
            if (fading)
                stray = std::max(stray, glm::length(shift - old_made));
        }
        CHECK(largest_step <= glm::length(drift) / 60.0f / period + 1e-4f);
        CHECK(stray <= period + glm::length(drift) * kBakeFrames / 60.0f);
        CHECK(std::abs(makings - int(glm::length(drift) * 600.0f / period)) <= 1);
        // Without a drift or a period it is made where it is and never anew; without a period nothing fades.
        CHECK(CloudMadeAhead(shift, glm::vec2(0.0f), period) == shift);
        CHECK(!CloudRemakeDue(shift, asked + glm::vec2(1.0e5f), 0.0f));
        CHECK(CloudFadeIn(shift, shift, 0.0f) == 1.0f);
    }
    // The generated layers (cloud_cubes.hpp): the cut leaves the share of the sky above the horizon the cover asks
    // for; the clouds have a lit and a shadowed side and are not of one tone; the rain deck is opaque above the
    // horizon and empty below.
    const GeneratedClouds clouds = GenerateClouds({true, true, true}, 0, {}, std::thread::hardware_concurrency());
    const auto direction = [](int face, int x, int y, int size) {
        const float u = 2.0f * (float(x) + 0.5f) / float(size) - 1.0f,
                    v = 2.0f * (float(y) + 0.5f) / float(size) - 1.0f;
        const std::array<glm::vec3, 6> d = {glm::vec3(1.0f, -v, -u), glm::vec3(-1.0f, -v, u), glm::vec3(u, 1.0f, v),
                                            glm::vec3(u, -1.0f, -v), glm::vec3(u, -v, 1.0f),  glm::vec3(-u, -v, -1.0f)};
        return d[size_t(face)];
    };
    // The share of the sky above the horizon (by solid angle) where `cube`'s alpha passes the middle of `cut`.
    const auto covered = [&](const CloudCube &cube, CoverCut::Remap cut) {
        const int n = cube.size;
        double inside = 0.0, total = 0.0;
        for (int face = 0; face < 6; ++face)
            for (int y = 0; y < n; ++y)
                for (int x = 0; x < n; ++x)
                {
                    const glm::vec3 d = direction(face, x, y, n);
                    if (d.y <= 0.0f)
                        continue;
                    const double weight = 1.0 / std::pow(double(glm::dot(d, d)), 1.5);
                    const float alpha = float(cube.a[((size_t(face) * n + y) * n + x) * 4 + 3]) / 255.0f;
                    inside += (alpha - cut.from) * cut.scale > 0.5f ? weight : 0.0;
                    total += weight;
                }
        return inside / total;
    };
    for (const float cover : {0.25f, 0.5f, 0.75f})
    {
        CHECK(std::abs(covered(clouds.base, clouds.base_cut.ForCover(cover)) - cover) < 0.03);
        CHECK(std::abs(covered(clouds.upper, clouds.upper_cut.ForCover(cover)) - cover) < 0.03);
    }
    // Another seed draws another sky (the alpha of most texels above the horizon differs), the same rain deck.
    {
        const GeneratedClouds other = GenerateClouds({true, true, true}, 1, {}, std::thread::hardware_concurrency());
        size_t differ = 0, above = 0;
        const int n = clouds.base.size;
        for (int face = 0; face < 6; ++face)
            for (int y = 0; y < n; ++y)
                for (int x = 0; x < n; ++x)
                    if (direction(face, x, y, n).y > 0.2f)
                    {
                        const size_t at = ((size_t(face) * n + y) * n + x) * 4 + 3;
                        differ += std::abs(int(clouds.base.a[at]) - int(other.base.a[at])) > 25;
                        ++above;
                    }
        CHECK(double(differ) / double(above) > 0.5);
        CHECK(other.rain.a == clouds.rain.a);
    }
    // Over the clouds half the cover keeps.
    const CoverCut::Remap half = clouds.base_cut.ForCover(0.5f);
    double sides = 0.0, sum = 0.0, top = 0.0, top2 = 0.0;
    int opaque = 0;
    for (size_t i = 0; i < clouds.base.a.size(); i += 4)
        if ((float(clouds.base.a[i + 3]) / 255.0f - half.from) * half.scale > 0.5f)
        {
            const double plus = clouds.base.a[i], minus = clouds.base.b[i], up = clouds.base.a[i + 1];
            sides += std::abs(plus - minus);
            sum += 0.5 * (plus + minus);
            top += up;
            top2 += up * up;
            ++opaque;
        }
    CHECK(opaque > 0);
    CHECK(sides / sum > 0.1);
    const double mean = top / opaque;
    CHECK(std::sqrt(top2 / opaque - mean * mean) / mean > 0.1);
    const int r = clouds.rain.size;
    bool deck = true;
    for (int face = 0; face < 6; ++face)
        for (int y = 0; y < r; ++y)
            for (int x = 0; x < r; ++x)
            {
                const float up = direction(face, x, y, r).y;
                const uint8_t alpha = clouds.rain.a[((size_t(face) * r + y) * r + x) * 4 + 3];
                deck = deck && (up > 0.0f ? alpha == 255 : alpha == 0);
            }
    CHECK(deck);

    // A generated layer's dense cloud in the shadow of a low sun takes the clear sky's own light by its ambient
    // response (not a black cut-out), at noon too; a game's own layers do not.
    {
        WeatherInput low{};
        low.sun_dir = {1.0f, 0.0f, 0.0f};
        low.daylight = 1.0f;
        const glm::vec3 evening_sky{0.8f, 0.35f, 0.15f}, view{-1.0f, 0.1f, 0.0f}, light{0.3f, 0.2f, 0.25f};
        const auto shade = [&](const WeatherInput &w, const CloudLayers &layers) {
            return glm::vec3(
                CloudShade(w, layers, glm::vec3(0.0f), glm::vec3(0.0f), 1.0f, 0.5f, view, evening_sky, light));
        };
        const CloudLayers generated{};
        CHECK(Near(shade(low, generated).r, 0.5f * light.r, 1e-4f));
        WeatherInput noon = low;
        noon.sun_dir = {0.0f, 1.0f, 0.0f};
        CHECK(Near(shade(noon, generated).g, 0.5f * light.g, 1e-4f));
        CloudLayers files = generated;
        files.from_files = true;
        WeatherInput lit = low;
        lit.sky_fill = glm::vec3(1.0f);
        CHECK(shade(lit, files).r < 1e-4f);
        // The sky's state carries that light for the generated layers only: the mean of the dome and the side.
        CHECK(ComputeSky(low, generated).cloud_light.r > 0.0f);
        CHECK(ComputeSky(low, files).cloud_light == glm::vec3(0.0f));
    }

    // A game's cloud files: by a low sun the part facing up warms on the sun's side and the
    // sheltered part cools; at night under a bright moon in view the part facing up is paler; by day nothing changes.
    {
        WeatherInput dusk{};
        dusk.sun_dir = glm::normalize(glm::vec3(1.0f, 0.02f, 0.0f));
        dusk.daylight = 0.6f;
        dusk.cloud_look = {1.0f, 1.0f, 1.0f, 1.0f};
        const glm::vec3 top_plus{0.2f, 0.9f, 0.2f}, top_minus{0.2f, 0.1f, 0.2f}; // facing up
        const glm::vec3 under_plus{0.2f, 0.1f, 0.2f}, under_minus{0.2f, 0.9f, 0.2f};
        const glm::vec3 to_sun = glm::normalize(glm::vec3(1.0f, 0.1f, 0.0f));
        const glm::vec3 top_lit = CloudTopsTint(dusk, top_plus, top_minus, to_sun);
        CHECK((top_lit.r > 1.5f && top_lit.b < 1.0f));
        CHECK(Max3Of(CloudTopsTint(dusk, under_plus, under_minus, to_sun)) < 1.0f);
        const glm::vec3 away = CloudTopsTint(dusk, top_plus, top_minus, -to_sun);
        CHECK(away.r < top_lit.r);

        WeatherInput night = dusk;
        night.sun_dir = glm::normalize(glm::vec3(1.0f, -0.5f, 0.0f));
        night.daylight = 0.0f;
        night.cloud_look.w = 0.0f;
        night.moon_dir = glm::normalize(glm::vec3(0.0f, 0.6f, 1.0f));
        night.moon_light = glm::vec3(0.5f);
        night.moon_size = 0.01f;
        night.cloud_tint.w = 1.0f;
        const glm::vec3 moonlit = CloudTopsTint(night, top_plus, top_minus, night.moon_dir);
        CHECK((moonlit.g > 1.3f && moonlit.b > 1.2f));
        WeatherInput no_disc = night;
        no_disc.moon_size = 0.0f;
        CHECK(Near(CloudTopsTint(no_disc, top_plus, top_minus, night.moon_dir).g, 1.0f, 1e-6f));

        WeatherInput noon = dusk;
        noon.sun_dir = glm::vec3(0.0f, 1.0f, 0.0f);
        noon.daylight = 1.0f;
        noon.cloud_look.w = 0.0f;
        const glm::vec3 day = CloudTopsTint(noon, top_plus, top_minus, to_sun);
        CHECK((Near(day.r, 1.0f, 1e-6f) && Near(day.g, 1.0f, 1e-6f) && Near(day.b, 1.0f, 1e-6f)));
    }
}

void CheckLighting()
{
    LightingInput input;
    input.sun_dir = {0.6f, 0.8f, 0.0f};
    input.sun_diffuse = {0.9f, 0.8f, 0.7f};
    input.ambient = {0.4f, 0.4f, 0.4f};
    input.view = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const LightingUniforms plain = ComputeLighting(input, LightingMaterial::Hull(), nullptr, Settings{});
    CHECK(Near(plain.u_fxLight[0][0], 0.6f, 1e-6f) && Near(plain.u_fxLight[0][1], 0.8f, 1e-6f));
    CHECK(Near(plain.u_fxLight[2][1], 1.0f, 1e-6f));
    // Sky and ground ambient average to the flat ambient the legacy pipeline used.
    for (int i = 0; i < 3; ++i)
        CHECK(Near(0.5f * (plain.u_fxLight[3][i] + plain.u_fxLight[4][i]), 0.4f, 1e-5f));
    CHECK(plain.u_fxLight[3][1] > plain.u_fxLight[4][1]);
    CHECK(plain.u_fxLight[0][3] == LightingMaterial::Hull().specular_power);

    // A rotated camera rotates the vectors, not their length.
    input.view = {0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, 0, 5, 6, 7, 1};
    const LightingUniforms rotated = ComputeLighting(input, LightingMaterial::Sail(), nullptr, Settings{});
    CHECK(Near(rotated.u_fxLight[0][2], 0.6f, 1e-6f) && Near(rotated.u_fxLight[0][1], 0.8f, 1e-6f));
    CHECK(rotated.u_fxLight[2][3] == LightingMaterial::Sail().translucency);
    // The sunlight through sails scales with Settings::sail_light (fx_sail_light) and only lights sails.
    Settings brighter;
    brighter.sail_light = 2.0f;
    CHECK(Near(ComputeLighting(input, LightingMaterial::Sail(), nullptr, brighter).u_fxLight[2][3],
               2.0f * LightingMaterial::Sail().translucency, 1e-6f));
    CHECK(ComputeLighting(input, LightingMaterial::Hull(), nullptr, brighter).u_fxLight[2][3] == 0.0f);

    // With a sky the upper hemisphere takes its hue (bluer than the lower one).
    SkyState sky;
    sky.dome = {0.2f, 0.4f, 0.8f};
    const LightingUniforms tinted = ComputeLighting(input, LightingMaterial::Character(), &sky, Settings{});
    // Relief scale: per material (the texture class sets the strength), scaled by the preset; characters at full scale
    // (their own strength, Settings::character_relief_strength, is applied per draw) and no material highlight.
    Settings half;
    half.normal_map_strength = 0.5f;
    CHECK(Near(ComputeLighting(input, LightingMaterial::Stone(), nullptr, half).u_fxLight[5][0], 0.5f, 1e-6f));
    CHECK(LightingMaterial::Stone().relief == LightingMaterial::Hull().relief &&
          LightingMaterial::Hull().relief > LightingMaterial::Sail().relief);
    CHECK(tinted.u_fxLight[5][0] == 1.0f && LightingMaterial::Character().specular_strength == 0.0f);
    // Each preset's relief strength and desaturation reach the shaders; Low carries none of the desaturation.
    for (QualityPreset preset : {QualityPreset::Low, QualityPreset::Medium, QualityPreset::High})
    {
        const Settings profile = Settings::FromPreset(preset);
        const auto light = ComputeLighting(input, LightingMaterial::Stone(), nullptr, profile);
        CHECK(Near(light.u_fxLight[5][0], LightingMaterial::Stone().relief * profile.normal_map_strength, 1e-6f));
        CHECK(Near(light.u_fxLight[5][2], 1.0f - profile.light_saturation, 1e-6f));
        CHECK(preset != QualityPreset::Low || light.u_fxLight[5][2] == 0.0f);
        CHECK(light.u_fxLight[1][0] == input.sun_diffuse[0]); // never change exposure on the CPU
    }
    CHECK(tinted.u_fxLight[3][2] > tinted.u_fxLight[3][0]);
    CHECK(tinted.u_fxLight[4][0] > tinted.u_fxLight[4][2]);
    // Tinted too, sky and ground average to the flat ambient per channel; a deep blue night dome keeps the ground
    // light positive (the night characters stay as bright as without the hemisphere).
    SkyState night;
    night.dome = {0.0005f, 0.001f, 0.02f};
    const LightingUniforms dark = ComputeLighting(input, LightingMaterial::Character(), &night, Settings{});
    for (const LightingUniforms *u : {&tinted, &dark})
        for (int i = 0; i < 3; ++i)
        {
            CHECK(Near(0.5f * (u->u_fxLight[3][i] + u->u_fxLight[4][i]), 0.4f, 1e-5f));
            CHECK(u->u_fxLight[4][i] > 0.0f);
        }

    Settings s;
    CHECK(PointLightBudget(s) == 0);
    s.lighting_flags = kLightingPoint; // baked geometry: dynamic point lights only
    CHECK(PointLightBudget(s) == 4);
    // The programs' run-time switches (fx_lighting.sh): the soft sun filter on Высокая, linear light only when asked.
    for (QualityPreset preset : {QualityPreset::Low, QualityPreset::Medium, QualityPreset::High})
    {
        Settings profile = Settings::FromPreset(preset);
        const auto light = ComputeLighting(input, LightingMaterial::Stone(), nullptr, profile);
        CHECK(light.u_fxLight[4][3] == (preset == QualityPreset::High ? 1.0f : 0.0f) && light.u_fxLight[5][3] == 0.0f);
        profile.lighting_flags |= kLightingLinear;
        CHECK(ComputeLighting(input, LightingMaterial::Stone(), nullptr, profile).u_fxLight[5][3] == 1.0f);
    }
    CHECK(PointLightBudget(Settings::FromPreset(QualityPreset::High)) == 8);
}

// Nothing is downgraded silently: every unsupported request is reported and fixed explicitly.
void CheckSupport()
{
    Support all;
    all.lut_3d = all.shadow_map = all.scene_depth = all.normal_map = true;
    all.lamp_depth = LampDepth::D24;
    all.msaa_samples = 4;
    all.msaa_depth = all.anisotropy = all.ao_volume = all.smaa = all.temporal = true;
    for (QualityPreset preset : {QualityPreset::Low, QualityPreset::Medium, QualityPreset::High})
    {
        const Settings settings = Settings::FromPreset(preset);
        CHECK(ValidateSettings(settings, all).empty());
        std::vector<std::string> changes;
        CHECK(ConstrainSettings(settings, all, changes) == settings && changes.empty());
        // The original look never depends on a capability; only «Низкая»'s upscale needs the post chain, and
        // without it the scene is native and nothing else changes.
        if (preset == QualityPreset::Low)
        {
            changes.clear();
            Settings native = settings;
            native.render_height = 0;
            native.sharpen = false; // RCAS is part of the upscale
            CHECK(ConstrainSettings(settings, Support{}, changes) == native && !changes.empty());
            CHECK(ValidateSettings(native, Support{}).empty());
        }
    }
    const Settings high = Settings::FromPreset(QualityPreset::High);

    // No sampleable scene depth: the sea's soft edges off.
    Support no_depth = all;
    no_depth.scene_depth = false;
    // ... and the render scale: the 3D drawn after the scene needs the scene depth on the display-size picture;
    // the sea's depth behind the water reads it too.
    CHECK(!ValidateSettings(high, no_depth).empty());
    std::vector<std::string> changes;
    Settings constrained = ConstrainSettings(high, no_depth, changes);
    CHECK(!constrained.sea_soft_edges && constrained.sea_cascades == high.sea_cascades &&
          constrained.render_height == 0);
    CHECK(high.sea_depth && !constrained.sea_depth);
    CHECK(!changes.empty());
    CHECK(constrained.shadows == high.shadows && constrained.bloom &&
          constrained.lighting_flags == high.lighting_flags);
    CHECK(ValidateSettings(constrained, no_depth).empty());

    // No shadow maps.
    Support no_shadow = all;
    no_shadow.shadow_map = false;
    changes.clear();
    constrained = ConstrainSettings(high, no_shadow, changes);
    CHECK(constrained.shadows == ShadowQuality::Off && constrained.lamp_shadows == high.lamp_shadows &&
          !changes.empty()); // sun
    // No 24-bit or float depth target: no lamp shadows (their faces' perspective depth), said; the sun stays.
    Support no_lamp_depth = all;
    no_lamp_depth.lamp_depth = LampDepth::None;
    changes.clear();
    constrained = ConstrainSettings(high, no_lamp_depth, changes);
    CHECK(constrained.lamp_shadows == 0 && constrained.shadows == high.shadows && !changes.empty());
    // At most 8 lamps per pixel (the grid's cell).
    Settings crowded = high;
    crowded.lamp_per_pixel = 12;
    changes.clear();
    CHECK(ConstrainSettings(crowded, all, changes).lamp_per_pixel == 8 && !changes.empty());
    // Filtered lamp shadows per pixel (the others one tap): 1..8.
    crowded = high;
    crowded.lamp_filtered = 0;
    changes.clear();
    CHECK(ConstrainSettings(crowded, all, changes).lamp_filtered == 1 && !changes.empty());

    // No R8 3D textures: no AO volume, said; the rest stays.
    Support no_ao = all;
    no_ao.ao_volume = false;
    changes.clear();
    constrained = ConstrainSettings(high, no_ao, changes);
    // ... and no lamp grid or room light: no lamp shadows either, said.
    CHECK(constrained.ao_volume == 0 && constrained.lamp_shadows == 0 && !changes.empty() &&
          constrained.shadows == high.shadows);
    // The slots of the lights that move are some of the lamp slots: at most two, never more than there are.
    Settings many_moving = high;
    many_moving.lamp_moving = 5;
    changes.clear();
    CHECK(ConstrainSettings(many_moving, all, changes).lamp_moving == 2 && !changes.empty());
    Settings no_lamps = high; // without lamp slots the number says nothing and is left alone
    no_lamps.lamp_shadows = 0;
    changes.clear();
    CHECK(ConstrainSettings(no_lamps, all, changes).lamp_moving == 2 && changes.empty());
    Settings five_lamps = high;
    five_lamps.lamp_shadows = 5;
    changes.clear();
    CHECK(ConstrainSettings(five_lamps, all, changes).lamp_shadows == 8 && !changes.empty());
    for (const uint8_t lamps : {uint8_t{4}, uint8_t{8}, uint8_t{16}})
    {
        Settings offered = high; // each count the options offer is drawn as asked
        offered.lamp_shadows = lamps;
        changes.clear();
        CHECK(ConstrainSettings(offered, all, changes).lamp_shadows == lamps && changes.empty());
    }
    // An AO volume without the fx lighting path has no shader to apply it: switched off, said.
    Settings unlit = high;
    unlit.lighting_flags = kLightingNone;
    unlit.shadows = ShadowQuality::Off;
    unlit.lamp_shadows = 0;
    unlit.town_light = false;
    unlit.town_walls = false;
    unlit.gloss = false;
    unlit.parallax = ParallaxQuality::Off;
    unlit.parallax_shadow = false;
    unlit.relief_cavity = false;
    unlit.wet_surfaces = 0;
    unlit.character_relief = CharacterRelief::Off;
    unlit.flash_lights = 0;
    changes.clear();
    CHECK(ConstrainSettings(unlit, all, changes).ao_volume == 0 && !changes.empty());
    // Gloss without per-pixel highlights has nothing to shape: switched off, said.
    Settings matte = high;
    matte.lighting_flags &= ~static_cast<uint32_t>(kLightingSpecular);
    changes.clear();
    CHECK(!ConstrainSettings(matte, all, changes).gloss && !changes.empty());
    // Wet surfaces are drawn by the lit / baked programs: without the fx lighting they are switched off, said.
    Settings unlit_wet = unlit;
    unlit_wet.ao_volume = 0;
    unlit_wet.wet_surfaces = 2;
    changes.clear();
    CHECK(ConstrainSettings(unlit_wet, all, changes).wet_surfaces == 0 && !changes.empty());
    Settings too_wet = high;
    too_wet.wet_surfaces = 7;
    changes.clear();
    CHECK(ConstrainSettings(too_wet, all, changes).wet_surfaces == 2 && !changes.empty());
    // Flash lights: none on «Низкая», more on Высокая than on Средняя; without per-pixel point lights none, said.
    CHECK(Settings::FromPreset(QualityPreset::Low).flash_lights == 0 &&
          Settings::FromPreset(QualityPreset::Medium).flash_lights > 0 &&
          Settings::FromPreset(QualityPreset::Medium).flash_lights < high.flash_lights);
    Settings no_points = high;
    no_points.lighting_flags &= ~static_cast<uint32_t>(kLightingPoint);
    changes.clear();
    CHECK(ConstrainSettings(no_points, all, changes).flash_lights == 0 && !changes.empty());
    Settings too_strong = high;
    too_strong.ao_volume = 9;
    changes.clear();
    CHECK(ConstrainSettings(too_strong, all, changes).ao_volume == kAoVolumeLevels && !changes.empty());
    // Our own town light relights through the fx lighting path: without it, switched off, said.
    Settings flat_town = high;
    flat_town.lighting_flags = kLightingNone;
    flat_town.shadows = ShadowQuality::Off;
    flat_town.lamp_shadows = 0;
    flat_town.ao_volume = 0;
    flat_town.town_walls = false;
    flat_town.gloss = false;
    flat_town.parallax = ParallaxQuality::Off;
    flat_town.parallax_shadow = false;
    flat_town.relief_cavity = false;
    flat_town.wet_surfaces = 0;
    flat_town.character_relief = CharacterRelief::Off;
    flat_town.flash_lights = 0;
    changes.clear();
    CHECK(!ConstrainSettings(flat_town, all, changes).town_light && !changes.empty());

    // «Низкая» makes nothing in the background but the far LODs (and even on a device that supports everything);
    // Высокая every product. What the gates of the renderer read (effects/), and its log line.
    {
        std::vector<std::string> low_changes;
        const BackgroundProducts low =
            BackgroundProductsFor(ConstrainSettings(Settings::FromPreset(QualityPreset::Low), all, low_changes));
        BackgroundProducts far_only;
        far_only.far_lods = true;
        CHECK(low == far_only);
        // A game's own materials are lit per pixel there too: indoors the volume keeps the sun out.
        Settings low_materials = Settings::FromPreset(QualityPreset::Low);
        low_materials.material_programs = true;
        CHECK(BackgroundProductsFor(low_materials).room_visibility);
        CHECK(BackgroundProductsFor(low_materials).Describe() == "far LODs, visibility volume of rooms");
        const BackgroundProducts top = BackgroundProductsFor(high);
        CHECK(top.far_lods && top.visibility && top.ao_volume && top.town_light && top.town_walls && top.lamp_shadows &&
              top.sun_shadows && top.relief && top.gloss && !top.upscale);
        // «Качество текстур» is the resolution only: 2, 1 and 0 top mips skipped.
        CHECK(TextureDegradation(TextureQuality::Low) == 2 && TextureDegradation(TextureQuality::Medium) == 1 &&
              TextureDegradation(TextureQuality::High) == 0);
        // «Обработка текстур»: the three choices decide on / off, the preset the quality. Off until the player turns
        // them on, on every preset; all on, «Средняя» and «Высокая» keep their own look, without the ×2.
        CHECK(TextureProcessing{} == (TextureProcessing{false, false, false}));
        for (const QualityPreset preset : {QualityPreset::Low, QualityPreset::Medium, QualityPreset::High})
        {
            const Settings base = Settings::FromPreset(preset);
            CHECK(!base.upscale);
            Settings same = base;
            ApplyTextureProcessing(same, {true, true, false});
            CHECK(preset == QualityPreset::Low || same == base);
            Settings bare = base;
            ApplyTextureProcessing(bare, {});
            CHECK(!BackgroundProductsFor(bare).relief && !BackgroundProductsFor(bare).upscale && !bare.gloss);
            // Every combination is valid as it is on a device that supports everything: nothing for ConstrainSettings
            // to switch off (it would log it as the device's).
            for (const bool normals : {false, true})
                for (const bool heights : {false, true})
                    for (const bool x2 : {false, true})
                    {
                        Settings s = base;
                        ApplyTextureProcessing(s, {normals, heights, x2});
                        CHECK(ValidateSettings(s, all).empty());
                        const BackgroundProducts p = BackgroundProductsFor(s);
                        CHECK(p.upscale == x2 && s.upscale == x2);
                        CHECK(p.relief == normals && ((s.lighting_flags & kLightingNormalMap) != 0) == normals);
                        // The height needs the normal maps: «Параллакс» without them draws and makes nothing.
                        CHECK(p.heights == (normals && heights));
                        CHECK((s.parallax != ParallaxQuality::Off) == (normals && heights) &&
                              s.relief_cavity == (normals && heights));
                        CHECK((s.character_relief == CharacterRelief::Off) == !normals);
                        CHECK(s.character_relief != CharacterRelief::Parallax || (normals && heights));
                        CHECK(!s.parallax_shadow || (normals && heights));
                        CHECK(s.wet_surfaces <= (normals && heights ? 2 : 1) &&
                              s.wet_surfaces == std::min<uint8_t>(base.wet_surfaces, normals && heights ? 2 : 1));
                        // Gloss is the preset's; its maps of the relief textures ride in the relief map: off with it.
                        CHECK(s.gloss == (base.gloss && normals) && p.gloss == (base.gloss && normals));
                        // What the presets keep deciding when an effect is on: its quality.
                        if (normals && preset != QualityPreset::Low)
                            CHECK(s.normal_map_size == base.normal_map_size &&
                                  s.normal_map_strength == base.normal_map_strength);
                        if (normals && heights && preset != QualityPreset::Low)
                            CHECK(s.parallax == base.parallax && s.parallax_shadow == base.parallax_shadow &&
                                  s.character_relief == base.character_relief);
                        // Nothing else of the preset changes (a relief on «Низкая» brings its per-pixel sun light).
                        Settings rest = s;
                        rest.lighting_flags = base.lighting_flags;
                        rest.upscale = base.upscale;
                        rest.gloss = base.gloss;
                        rest.parallax = base.parallax;
                        rest.parallax_shadow = base.parallax_shadow;
                        rest.relief_cavity = base.relief_cavity;
                        rest.character_relief = base.character_relief;
                        rest.wet_surfaces = base.wet_surfaces;
                        rest.visibility = base.visibility;
                        rest.normal_map_size = base.normal_map_size;
                        rest.normal_map_strength = base.normal_map_strength;
                        CHECK(rest == base);
                        if (preset != QualityPreset::Low)
                            CHECK((s.lighting_flags | kLightingNormalMap) ==
                                      (base.lighting_flags | kLightingNormalMap) &&
                                  s.visibility);
                    }
        }
        // On «Низкая», which draws no relief, an effect turned on takes «Средняя»'s quality, lit by the sun per pixel,
        // without the visibility volume's bake; nothing else of «Средняя» comes with it.
        const Settings medium = Settings::FromPreset(QualityPreset::Medium);
        Settings low_relief = Settings::FromPreset(QualityPreset::Low);
        ApplyTextureProcessing(low_relief, {true, true, false});
        CHECK(low_relief.lighting_flags == (kLightingPerPixel | kLightingNormalMap | kLightingAerial) &&
              !low_relief.visibility && low_relief.normal_map_size == medium.normal_map_size &&
              low_relief.normal_map_strength == medium.normal_map_strength &&
              low_relief.parallax == ParallaxQuality::Offset && !low_relief.parallax_shadow &&
              low_relief.relief_cavity && low_relief.character_relief == CharacterRelief::Normals &&
              low_relief.shadows == ShadowQuality::Off && !low_relief.gloss && !low_relief.town_light &&
              low_relief.render_height == kLowRenderHeight);
        CHECK(BackgroundProductsFor(low_relief).Describe() == "far LODs, relief maps with heights");
        Settings low_normals = Settings::FromPreset(QualityPreset::Low);
        ApplyTextureProcessing(low_normals, {true, false, false});
        CHECK(BackgroundProductsFor(low_normals).relief && !BackgroundProductsFor(low_normals).heights);
        Settings low_x2 = Settings::FromPreset(QualityPreset::Low);
        ApplyTextureProcessing(low_x2, {false, true, true});
        BackgroundProducts far_and_x2 = far_only;
        far_and_x2.upscale = true;
        CHECK(BackgroundProductsFor(low_x2) == far_and_x2);
        // «Высокая» with the height off: the normals and the gloss stay, the parallax, its shadow, the cavity, the
        // characters' parallax and the puddles go.
        Settings high_flat = high;
        ApplyTextureProcessing(high_flat, {true, false, false});
        CHECK(high_flat.gloss && high_flat.parallax == ParallaxQuality::Off && !high_flat.relief_cavity &&
              high_flat.character_relief == CharacterRelief::Normals && high_flat.wet_surfaces == 1 &&
              BackgroundProductsFor(high_flat).relief && !BackgroundProductsFor(high_flat).heights &&
              BackgroundProductsFor(high_flat).gloss);
        // What needs the lit draws goes without them: no visibility volume.
        Settings unlit = high;
        unlit.lighting_flags = kLightingNone;
        const BackgroundProducts dark = BackgroundProductsFor(unlit);
        CHECK(!dark.visibility && !dark.relief && !dark.gloss);
    }

    // No 3D textures: the post chain is reduced to its plain copy; MSAA is the renderer's and stays.
    Support no_lut = all;
    no_lut.lut_3d = false;
    changes.clear();
    constrained = ConstrainSettings(high, no_lut, changes);
    CHECK(!constrained.tonemap && !constrained.bloom && !constrained.sun_shafts && !constrained.dither);
    CHECK(constrained.msaa == high.msaa && constrained.PostIsIdentity());
    CHECK(ValidateSettings(constrained, no_lut).empty());

    // MSAA without depth resolve: the multisampled scene keeps MSAA and gives up the render scale, whose depth copy
    // reads the scene's depth; the sea reads its own single-sample backdrop and keeps its soft edges and its depth
    // behind the water.
    Support no_msaa_depth = all;
    no_msaa_depth.msaa_depth = false;
    changes.clear();
    constrained = ConstrainSettings(high, no_msaa_depth, changes);
    CHECK(constrained.msaa == high.msaa && constrained.sea_soft_edges && constrained.render_height == 0 &&
          constrained.sea_depth && !changes.empty());
    // Only 2x for the scene target formats (per-format caps): 4x (fx_msaa=4) is lowered to 2x, reported, alpha to
    // coverage stays.
    Support msaa_x2 = all;
    msaa_x2.msaa_samples = 2;
    Settings msaa_x4 = high;
    msaa_x4.msaa = 4;
    changes.clear();
    constrained = ConstrainSettings(msaa_x4, msaa_x2, changes);
    CHECK(constrained.msaa == 2 && constrained.alpha_to_coverage && !constrained.smaa && !changes.empty());
    CHECK(ValidateSettings(constrained, msaa_x2).empty() && !ValidateSettings(msaa_x4, msaa_x2).empty());
    // No MSAA at all: alpha to coverage goes with it, and then depth-based effects are fine again.
    Support no_msaa = no_msaa_depth;
    no_msaa.msaa_samples = 1;
    changes.clear();
    constrained = ConstrainSettings(high, no_msaa, changes);
    CHECK(constrained.msaa == 1 && !constrained.alpha_to_coverage && constrained.sea_soft_edges);
    // ... and SMAA takes over the anti-aliasing, reported (PowerVR, minimal GLES, a failed MSAA self-test).
    CHECK(constrained.smaa && !high.smaa && !changes.empty());
    CHECK(ValidateSettings(constrained, no_msaa).empty());
    // Without the post chain there is no SMAA either: MSAA goes, reported as no anti-aliasing at all.
    Support no_msaa_no_lut = no_msaa;
    no_msaa_no_lut.lut_3d = false;
    changes.clear();
    constrained = ConstrainSettings(high, no_msaa_no_lut, changes);
    CHECK(constrained.msaa == 1 && !constrained.smaa && constrained.PostIsIdentity() && constrained.render_height == 0);
    CHECK(!changes.empty());
    // ... nor without its tables: SMAA asked for explicitly is switched off, reported.
    Support no_msaa_no_r8 = no_msaa;
    no_msaa_no_r8.smaa = false;
    changes.clear();
    constrained = ConstrainSettings(high, no_msaa_no_r8, changes);
    CHECK(constrained.msaa == 1 && !constrained.smaa && !changes.empty());
    Settings smaa_on = high;
    smaa_on.smaa = true;
    changes.clear();
    CHECK(!ConstrainSettings(smaa_on, no_msaa_no_r8, changes).smaa && !changes.empty());
    // An explicit MSAA off (fx_msaa=1) is the player's choice, not a missing capability: no SMAA is added.
    Settings msaa_off = high;
    msaa_off.msaa = 1;
    msaa_off.alpha_to_coverage = false;
    changes.clear();
    CHECK(!ConstrainSettings(msaa_off, no_msaa, changes).smaa && changes.empty());
    // The internal height's range; the upscale is part of the post chain (3D textures), the sharpening part of the
    // upscale: neither makes the post effects non-identical by itself.
    Settings scaled = high;
    scaled.render_height = 100;
    changes.clear();
    CHECK(ConstrainSettings(scaled, all, changes).render_height == 360 && !changes.empty());
    scaled.render_height = 1000;
    Settings only_scaled;
    only_scaled.render_height = 1000;
    only_scaled.sharpen = true;
    CHECK(Settings{}.PostIsIdentity() && only_scaled.PostIsIdentity());
    CHECK(RendererStateFor(scaled).render_height == 1000);
    changes.clear();
    CHECK(ConstrainSettings(only_scaled, no_lut, changes).render_height == 0 && !changes.empty());
    const RendererState state = RendererStateFor(high);
    CHECK(state.msaa_samples == high.msaa && state.alpha_to_coverage && state.max_anisotropy == high.anisotropy);
    CHECK(RendererStateFor(Settings{}).msaa_samples == 1 && !RendererStateFor(Settings{}).alpha_to_coverage);
    Support no_aniso = all;
    no_aniso.anisotropy = false;
    changes.clear();
    CHECK(ConstrainSettings(high, no_aniso, changes).anisotropy == 1 && !changes.empty());

    // No EAC textures: normal maps and gloss maps go, and so does the shader define.
    Support no_rg = all;
    no_rg.normal_map = false;
    changes.clear();
    constrained = ConstrainSettings(high, no_rg, changes);
    // Gloss, the parallax, its self-shadow and the cavity go with them.
    CHECK(!changes.empty() && !constrained.gloss && !constrained.parallax_shadow && !constrained.relief_cavity &&
          constrained.character_relief == CharacterRelief::Off && !(constrained.lighting_flags & kLightingNormalMap) &&
          constrained.parallax == ParallaxQuality::Off);
    const Settings medium = Settings::FromPreset(QualityPreset::Medium);
    CHECK(Settings::FromPreset(QualityPreset::Low).parallax == ParallaxQuality::Off &&
          medium.parallax == ParallaxQuality::Offset && medium.parallax <= high.parallax);
    // The self-shadow needs occlusion mapping, which no preset below Высокая has.
    CHECK(!medium.parallax_shadow && (!high.parallax_shadow || high.parallax == ParallaxQuality::Occlusion));
    // The characters' relief: their normal maps on Средняя, none on Низкая, at least as much on Высокая. Without the
    // parallax their normal maps stay.
    CHECK(Settings::FromPreset(QualityPreset::Low).character_relief == CharacterRelief::Off &&
          medium.character_relief == CharacterRelief::Normals && medium.character_relief <= high.character_relief);
    {
        Settings flat = high;
        flat.character_relief = CharacterRelief::Parallax;
        flat.parallax = ParallaxQuality::Off;
        flat.parallax_shadow = false;
        changes.clear();
        CHECK(ConstrainSettings(flat, all, changes).character_relief == CharacterRelief::Normals && !changes.empty());
    }
    {
        // The characters' skin colour (skin_tone.hpp): a face of warm texels around one colour, with brown hair beside
        // it; its own skin passes, blue cloth, grey steel and black do not, and a grey face is no reference.
        std::vector<uint8_t> face;
        for (int i = 0; i < 200; ++i)
        {
            const int d = (i * 7) % 21 - 10;
            const uint8_t skin[3] = {static_cast<uint8_t>(190 + d), static_cast<uint8_t>(130 + d / 2),
                                     static_cast<uint8_t>(100 + d / 3)};
            const uint8_t hair[3] = {70, 45, 25};
            face.insert(face.end(), skin, skin + 3);
            if (i % 3 == 0)
                face.insert(face.end(), hair, hair + 3);
        }
        const SkinTone tone = MakeSkinTone(face);
        CHECK(tone.valid && SkinLikeness(tone, 190 / 255.0f, 130 / 255.0f, 100 / 255.0f) > 0.9f &&
              SkinLikeness(tone, 60 / 255.0f, 80 / 255.0f, 150 / 255.0f) == 0.0f &&
              SkinLikeness(tone, 120 / 255.0f, 120 / 255.0f, 125 / 255.0f) == 0.0f &&
              SkinLikeness(tone, 0.0f, 0.0f, 0.0f) == 0.0f);
        CHECK(PackSkinTone(tone)[7] == 1.0f && PackSkinTone(SkinTone{})[0] == -1.0f);
        CHECK(TorsoSkinMask(SkinTone{}, 1.0f, 0.7f, 0.5f, 0.3f) == 1.0f &&
              TorsoSkinMask(SkinTone{}, 0.25f, 0.7f, 0.5f, 0.3f) == 0.5f &&
              TorsoSkinMask(SkinTone{}, 0.0f, 0.7f, 0.5f, 0.3f) == 0.0f &&
              TorsoSkinMask(tone, 1.0f, 190 / 255.0f, 130 / 255.0f, 100 / 255.0f) > 0.9f &&
              TorsoSkinMask(tone, 1.0f, 60 / 255.0f, 80 / 255.0f, 150 / 255.0f) == 0.0f);
        // A gloss-only draw needs the reference as a relief draw does; nothing else of a character does.
        CHECK(DrawNeedsSkinTone(true, false, true, true, true) && DrawNeedsSkinTone(false, true, true, true, true));
        CHECK(!DrawNeedsSkinTone(false, false, true, true, true) && !DrawNeedsSkinTone(true, true, false, true, true) &&
              !DrawNeedsSkinTone(true, true, true, false, true) && !DrawNeedsSkinTone(true, true, true, true, false));
        std::vector<uint8_t> grey;
        for (int i = 0; i < 100; ++i)
        {
            const uint8_t g[3] = {static_cast<uint8_t>(130 + i % 5), static_cast<uint8_t>(128 + i % 5),
                                  static_cast<uint8_t>(126 + i % 5)};
            grey.insert(grey.end(), g, g + 3);
        }
        CHECK(!MakeSkinTone(grey).valid && !MakeSkinTone(std::span<const uint8_t>(face.data(), 30)).valid);
        std::vector<uint8_t> red_paint;
        for (int i = 0; i < 100; ++i)
            red_paint.insert(red_paint.end(), {255, 20, 0});
        const SkinTone paint = MakeSkinTone(red_paint);
        CHECK((!paint.valid && std::isfinite(paint.r) && std::isfinite(paint.g) && std::isfinite(paint.inv_rr) &&
               PackSkinTone(paint)[0] == -1.0f));
    }
    CHECK(ClassifyTextureName("characters/blaze").relief == ReliefClass::Character &&
          ReliefHasHeight(ReliefClass::Character) && ReliefDepthTexels(ReliefClass::Character) > 0.0f);
    CHECK(high.relief_cavity && Settings::FromPreset(QualityPreset::Medium).relief_cavity &&
          !Settings::FromPreset(QualityPreset::Low).relief_cavity);
    CHECK(ReliefDepthTexels(ReliefClass::Stone) > ReliefDepthTexels(ReliefClass::Building) &&
          ReliefDepthTexels(ReliefClass::Building) > ReliefDepthTexels(ReliefClass::Plaster) &&
          ReliefDepthTexels(ReliefClass::Plaster) > ReliefDepthTexels(ReliefClass::Wood) &&
          ReliefDepthTexels(ReliefClass::Wood) > ReliefDepthTexels(ReliefClass::Prop) &&
          ReliefDepthTexels(ReliefClass::Prop) > ReliefDepthTexels(ReliefClass::Metal) &&
          ReliefDepthTexels(ReliefClass::Metal) > 0.0f && ReliefDepthTexels(ReliefClass::HeightMap) > 0.0f);
    // Medium and High soften generated normals and added light; Low retains the legacy strengths and colour.
    for (const Settings &preset : {Settings::FromPreset(QualityPreset::Medium), high})
        CHECK(preset.normal_map_strength < 1.0f && preset.light_saturation < 1.0f);
    CHECK(Settings::FromPreset(QualityPreset::Low).normal_map_strength == 1.0f &&
          Settings::FromPreset(QualityPreset::Low).light_saturation == 1.0f);

    // Inconsistent requests are reported as well.
    Settings odd;
    odd.sun_shafts = true;                  // without bloom
    odd.lighting_flags = kLightingSpecular; // without per-pixel lighting
    odd.shadows = ShadowQuality::Soft;
    CHECK(!ValidateSettings(odd, all).empty());
    changes.clear();
    constrained = ConstrainSettings(odd, all, changes);
    CHECK(!changes.empty() && constrained == Settings{});
    CHECK(Support{}.Describe().find("NO") != std::string::npos && all.Describe().find("NO") == std::string::npos);

    // The temporal anti-aliasing replaces MSAA, alpha to coverage and SMAA, said in one line; a device without
    // half-float targets keeps them and is told why.
    Settings temporal = high;
    temporal.temporal = true;
    changes.clear();
    constrained = ConstrainSettings(temporal, all, changes);
    CHECK(constrained.temporal && constrained.msaa == 1 && !constrained.alpha_to_coverage && !constrained.smaa &&
          changes.size() == 1 && RendererStateFor(constrained).temporal);
    Support no_half_float = all;
    no_half_float.temporal = false;
    changes.clear();
    constrained = ConstrainSettings(temporal, no_half_float, changes);
    CHECK(!constrained.temporal && constrained.msaa == high.msaa && changes.size() == 1);
}

void CheckLightFalloff()
{
    {
        // A type with its own profile (Caribbean Legend's lights.ini candle: range 4, core 2.66, width 1.71,
        // brightness 0.015): full light inside the core but for the window 1 - d²/r², then the falloff, all squared;
        // a hundred times its brightness over pi (1.5 / pi: a candle's light on a surface a metre away is about half
        // of its colour).
        const LightShape candle = ShapeOfProfile(4.0f, {2.66f, 1.71f, 0.015f});
        const float inside = 1.0f - 1.0f / 16.0f; // d = 1
        CHECK(Near(LightFalloffAt(candle, 1.0f), 0.4774648f * inside * inside, 1e-5f));
        const float beyond = (1.0f - 9.0f / 16.0f) / (1.0f + (0.34f / 1.71f) * (0.34f / 1.71f)); // d = 3
        CHECK(Near(LightFalloffAt(candle, 3.0f), 0.4774648f * beyond * beyond, 1e-5f));
        CHECK(LightFalloffAt(candle, 4.0f) == 0.0f);
        CHECK(ShapeOfProfile(4.0f, {2.66f, 0.0f, 0.015f}) == LightShape{}); // no width: no profile
    }
    // The game's lights.ini lamp, candle and torch: their light in linear light as the relight had it (the D3D
    // attenuation squared, windowed at the distance where it falls to kGameLightFloor), against the new falloff.
    struct Game
    {
        float range, att0, att1, att2;
    };
    const auto game = [](const Game &g, float d, float reach) {
        const float x = std::min(d / reach, 1.0f);
        const float w = (1.0f - x * x * x * x) * (1.0f - x * x * x * x);
        const float a = w / std::max(g.att0 + g.att1 * std::max(d, kGameLightNear) +
                                         g.att2 * std::max(d, kGameLightNear) * std::max(d, kGameLightNear),
                                     1e-3f);
        return a * a;
    };
    const LightFalloff falloff;
    for (const Game g : {Game{40.0f, 0.2f, 0.8f, 0.05f}, Game{15.0f, 0.5f, 0.0f, 1.5f}, Game{40.0f, 1.2f, 0.9f, 0.0f},
                         Game{32.0f, 0.1f, 3.0f, 0.3f}, Game{55.0f, 0.9f, 0.2f, 0.02f}})
    {
        const LightShape shape = ShapeOfGameLight(g.range, g.att0, g.att1, g.att2, falloff);
        const float reach = shape.range / falloff.reach; // the game light's own reach
        // It ends further than the game's light, at most its reach times `reach`, and nowhere beyond.
        CHECK(reach > 0.5f && reach <= std::min(g.range, kGameLightReach) + 1e-3f);
        CHECK(LightFalloffAt(shape, shape.range) == 0.0f && LightFalloffAt(shape, 0.95f * reach) > 0.0f);
        CHECK(LightFalloffAt(shape, 1.1f * reach) > 0.0f); // the game's light was gone there
        // `level` times the game's in the middle of its reach; never hotter than that next to the flame.
        const float match = kMatchShare * reach;
        CHECK(Near(LightFalloffAt(shape, match), falloff.level * game(g, match, reach),
                   1e-3f * game(g, match, reach) + 1e-7f));
        CHECK(LightFalloffAt(shape, 0.0f) <= falloff.level * game(g, kGameLightNear, reach) * 1.001f);
        CHECK(shape.core >= falloff.core);
        // Falls with the distance; the square root is the gamma-space value.
        float previous = 1e30f;
        for (int i = 0; i <= 200; ++i)
        {
            const float a = LightFalloffAt(shape, 0.1f * i);
            CHECK(a <= previous && a >= 0.0f);
            previous = a;
        }
        CHECK(Near(LightFalloffGammaAt(shape, 1.0f), std::sqrt(LightFalloffAt(shape, 1.0f)), 1e-6f));
    }
    // The lamp of lights.ini: less than half as hot right by the flame, about as strong at 1-2 m, further reaching.
    {
        const Game lamp{40.0f, 0.2f, 0.8f, 0.05f};
        const LightShape shape = ShapeOfGameLight(lamp.range, lamp.att0, lamp.att1, lamp.att2, falloff);
        const float reach = shape.range / falloff.reach;
        std::printf("light falloff: lamp reach %.2f -> %.2f m, core %.2f m; at 0.15 m %.3f (game %.3f), 1 m %.3f "
                    "(%.3f), 4 m %.4f (%.4f), 8 m %.4f (%.4f)\n",
                    reach, shape.range, shape.core, LightFalloffAt(shape, 0.15f), game(lamp, 0.15f, reach),
                    LightFalloffAt(shape, 1.0f), game(lamp, 1.0f, reach), LightFalloffAt(shape, 4.0f),
                    game(lamp, 4.0f, reach), LightFalloffAt(shape, 8.0f), game(lamp, 8.0f, reach));
        CHECK(LightFalloffAt(shape, 0.15f) < 0.5f * game(lamp, 0.15f, reach));
        CHECK(LightFalloffAt(shape, 4.0f) > game(lamp, 4.0f, reach) && LightFalloffAt(shape, 8.0f) > 0.0f &&
              game(lamp, 8.0f, reach) == 0.0f);
    }
    // A longer reach, a larger core, a lower level each do what they say.
    {
        const LightShape base = ShapeOfGameLight(40.0f, 0.2f, 0.8f, 0.05f, falloff);
        const LightShape far = ShapeOfGameLight(40.0f, 0.2f, 0.8f, 0.05f, {2.4f, 0.4f, 0.85f});
        const LightShape soft = ShapeOfGameLight(40.0f, 0.2f, 0.8f, 0.05f, {1.6f, 0.8f, 0.85f});
        const LightShape dim = ShapeOfGameLight(40.0f, 0.2f, 0.8f, 0.05f, {1.6f, 0.4f, 0.5f});
        CHECK(far.range > base.range &&
              LightFalloffAt(far, 0.9f * base.range) > LightFalloffAt(base, 0.9f * base.range));
        CHECK(soft.core > base.core && LightFalloffAt(soft, 0.0f) < LightFalloffAt(base, 0.0f));
        CHECK(LightFalloffAt(dim, 2.0f) < LightFalloffAt(base, 2.0f));
    }
    // A light that gives nothing lights nothing.
    CHECK(ShapeOfGameLight(10.0f, 0.0f, 0.0f, 0.0f, falloff).range == 0.0f &&
          ShapeOfGameLight(0.0f, 1.0f, 0.0f, 0.0f, falloff).range == 0.0f);
}

void CheckLights()
{
    PointLight torch;
    torch.position = {0.0f, 2.0f, 0.0f};
    torch.color = {1.0f, 0.6f, 0.3f};
    torch.range = 10.0f;
    torch.intensity = 1.0f;
    torch.core = 0.4f;
    // The falloff of its shape inside the radius, nothing beyond it.
    CHECK(Near(LightAttenuation(torch, 0.0f), 1.0f / 0.4f, 1e-5f));
    CHECK(LightAttenuation(torch, 10.01f) == 0.0f && LightAttenuation(torch, 10.0f) == 0.0f);
    float previous = 1e9f;
    for (int i = 0; i <= 100; ++i)
    {
        const float a = LightAttenuation(torch, 0.1f * i);
        CHECK(a <= previous && a >= 0.0f);
        previous = a;
    }

    // Selection: strongest at the object first, unreachable lights dropped, the overflow counted.
    std::vector<PointLight> lights;
    for (int i = 0; i < 12; ++i)
    {
        PointLight light = torch;
        light.position = {3.0f * i, 2.0f, 0.0f};
        light.baked = i % 2 == 0;
        lights.push_back(light);
    }
    const LightSelection four = SelectLights(lights, {0.0f, 1.0f, 0.0f}, 1.0f, 4);
    CHECK(four.count == 4 && four.dropped == 0); // lights at x = 0, 3, 6, 9 reach; x = 12 and beyond do not
    CHECK(four.lights[0].position[0] == 0.0f && four.lights[3].position[0] == 9.0f);
    const LightSelection crowded = SelectLights(lights, {15.0f, 1.0f, 0.0f}, 6.0f, 4);
    CHECK(crowded.count == 4 && crowded.dropped > 0);
    CHECK(SelectLights(lights, {15.0f, 1.0f, 0.0f}, 6.0f, 8).dropped < crowded.dropped);
    CHECK(SelectLights(lights, {500.0f, 0.0f, 0.0f}, 1.0f, 8).count == 0);
    CHECK(SelectLights(lights, {0.0f, 1.0f, 0.0f}, 1.0f, 100).count <= kMaxPointLights);
    // Geometry with baked vertex colours: baked lights are left out, dynamic ones stay.
    const LightSelection dynamic = SelectLights(lights, {0.0f, 1.0f, 0.0f}, 1.0f, 8, false);
    CHECK(dynamic.count == 2 && !dynamic.lights[0].baked && !dynamic.lights[1].baked);
    // A brighter light further away can outrank a dim one nearby.
    lights[3].color = {64.0f, 64.0f, 64.0f};
    CHECK(SelectLights(lights, {0.0f, 1.0f, 0.0f}, 1.0f, 1).lights[0].position[0] == 9.0f);

    // A wall of a large baked mesh next to a torch: chosen at the wall's own sphere, the torch lights it, and the
    // choice does not depend on anything else (there is no camera in it: the renderer passes the draw's bounds).
    {
        PointLight wall_torch = torch;
        wall_torch.position = {40.0f, 2.0f, 0.0f};
        std::vector<PointLight> town(6, torch);
        for (int i = 0; i < 6; ++i)
            town[i].position = {-60.0f + 4.0f * i, 2.0f, 0.0f}; // far from the wall
        town.push_back(wall_torch);
        const LightSelection wall = SelectLights(town, {41.0f, 2.0f, 0.0f}, 3.0f, 4, true, true);
        CHECK(wall.count == 1 && wall.lights[0].position[0] == 40.0f && wall.lights[0].color[0] == torch.color[0]);
    }
    // Rank fade: as a left-out light catches up with the weakest kept one, the kept one dims to nothing, so the
    // swap of the two is continuous; with a clear lead it keeps its full colour.
    {
        PointLight a = torch, b = torch;
        a.position = {0.0f, 0.0f, 0.0f};
        b.position = {0.0f, 0.0f, 0.0f};
        a.color = {1.0f, 1.0f, 1.0f};
        float previous_weight = 1.0f;
        for (int step = 0; step <= 10; ++step)
        {
            b.color = {0.1f * step, 0.1f * step, 0.1f * step}; // catches up with a
            const PointLight pair[2] = {a, b};
            const LightSelection one = SelectLights(pair, {0.0f, 0.0f, 0.0f}, 0.0f, 1, true, true);
            CHECK(one.count == 1 && one.lights[0].color[0] <= previous_weight + 1e-6f);
            previous_weight = one.lights[0].color[0];
            if (step <= 4)
                CHECK(Near(one.lights[0].color[0], 1.0f, 1e-6f)); // b at most 40 %: a keeps all of its light
        }
        CHECK(previous_weight < 1e-6f); // equal scores: the kept light is faded out completely
        const PointLight pair[2] = {a, b};
        CHECK(SelectLights(pair, {0.0f, 0.0f, 0.0f}, 0.0f, 1).lights[0].color[0] == 1.0f); // fade off: unchanged
    }

    // Uniform packing: view-space position, the shape, spot cone as scale and bias.
    std::array<float, 16> view = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -1, -2, -3, 1};
    LightSelection selection;
    selection.count = 2;
    selection.dropped = 3;
    selection.lights[0] = torch;
    selection.lights[1] = torch;
    selection.lights[1].direction = {0.0f, -1.0f, 0.0f};
    selection.lights[1].cos_inner = 0.9f;
    selection.lights[1].cos_outer = 0.7f;
    selection.lights[1].falloff = 2.0f;
    const PointLightUniforms packed = PackPointLights(selection, view);
    CHECK(packed.u_fxPointCount[0] == 2.0f && packed.dropped == 3);
    CHECK(Near(packed.u_fxPoint[0][0], -1.0f, 1e-6f) && Near(packed.u_fxPoint[0][1], 0.0f, 1e-6f) &&
          packed.u_fxPoint[0][3] == 10.0f);
    CHECK(packed.u_fxPoint[1][3] == 1.0f && Near(packed.u_fxPoint[2][0], 0.16f, 1e-6f) &&
          packed.u_fxPoint[2][1] == 0.0f);
    CHECK(packed.u_fxPoint[2][2] == 0.0f && packed.u_fxPoint[2][3] == 1.0f); // point light: cone factor is always 1
    const float scale = packed.u_fxPoint[6][2], bias = packed.u_fxPoint[6][3];
    CHECK(Near(0.9f * scale + bias, 1.0f, 1e-4f) && Near(0.7f * scale + bias, 0.0f, 1e-4f) &&
          packed.u_fxPoint[7][3] == 2.0f);
}

void CheckFlashes()
{
    // Envelope: rises over ~30 ms, then (1 - t / decay)² to nothing; decays of 0.15..0.4 s by kind.
    const FlashProfile &gun = FlashProfileOf(FlashKind::Gunshot);
    const FlashProfile &cannon = FlashProfileOf(FlashKind::Cannon);
    const FlashProfile &ship = FlashProfileOf(FlashKind::ShipExplosion);
    CHECK(gun.rise <= 0.04f && cannon.rise <= 0.04f && ship.rise <= 0.04f);
    CHECK(gun.decay >= 0.15f && gun.decay < cannon.decay && cannon.decay < ship.decay && ship.decay <= 0.4f);
    CHECK(FlashEnvelope(cannon, 0.0f) == 0.0f && Near(FlashEnvelope(cannon, 0.5f * cannon.rise), 0.5f, 1e-5f));
    CHECK(Near(FlashEnvelope(cannon, cannon.rise), 1.0f, 1e-5f));
    CHECK(Near(FlashEnvelope(cannon, cannon.rise + 0.5f * cannon.decay), 0.25f, 1e-4f));
    CHECK(FlashEnvelope(cannon, cannon.rise + cannon.decay) == 0.0f);
    const LightFalloff falloff;
    for (int k = 0; k < kFlashKinds; ++k)
    {
        // Every kind lights as far as its range (the game light's reach times the falloff's), and nowhere beyond; the
        // wide ones are the narrower light scaled up, not cut at the game lights' reach.
        const FlashProfile &p = FlashProfileOf(static_cast<FlashKind>(k));
        const LightShape shape = FlashShapeOf(p, falloff);
        CHECK(shape.range > 0.5f * p.range && shape.range < falloff.reach * p.range);
        CHECK(LightFalloffAt(shape, shape.range) == 0.0f && LightFalloffAt(shape, 0.5f * p.range) > 0.0f);
    }
    {
        // Scaled in space: the ship explosion at 3 times the distance is what a 20 m flash is at the distance.
        const FlashProfile wide{{1.0f, 1.0f, 1.0f}, 60.0f, 0.03f, 0.2f}, base{{1.0f, 1.0f, 1.0f}, 20.0f, 0.03f, 0.2f};
        const LightShape a = FlashShapeOf(wide, falloff), b = FlashShapeOf(base, falloff);
        CHECK(Near(a.range, 3.0f * b.range, 1e-3f) && Near(LightFalloffAt(a, 15.0f), LightFalloffAt(b, 5.0f), 1e-5f));
    }
    const float cannon_range = FlashShapeOf(cannon, falloff).range, ship_range = FlashShapeOf(ship, falloff).range;

    const glm::vec3 eye{0.0f, 0.0f, 0.0f};
    std::vector<PointLight> out;
    const auto lit = [&](const FlashLights &f) {
        out.clear();
        f.AppendTo(out, falloff);
        return out.size();
    };
    {
        // Dark in the frame it is reported, lit from the next one (it ages with the frame it was reported in), at its
        // peak after the rise, gone after rise + decay.
        FlashLights f;
        f.Add(FlashKind::Cannon, {3.0f, 0.0f, 0.0f});
        CHECK(lit(f) == 0);
        f.Update(0.016f, eye, 4); // the frame it was reported in is presented
        CHECK(lit(f) == 1 && Near(out[0].color[0], cannon.color[0] * 0.016f / cannon.rise, 1e-3f));
        f.Update(cannon.rise - 0.016f, eye, 4);
        CHECK(lit(f) == 1 && Near(out[0].color[0], cannon.color[0], 1e-4f) && out[0].range == cannon_range &&
              !out[0].baked);
        f.Update(cannon.decay, eye, 4);
        CHECK(f.Count() == 0 && lit(f) == 0);
        // Cap 0 («Низкая»): nothing lights.
        f.Add(FlashKind::Cannon, {3.0f, 0.0f, 0.0f});
        f.Update(0.0f, eye, 0);
        f.Update(0.02f, eye, 0);
        CHECK(lit(f) == 0);
    }
    {
        // The same event reported twice in one frame (ShipExplode + blast_inv):
        // one flash, the stronger kind.
        FlashLights f;
        f.Add(FlashKind::Explosion, {10.0f, 0.0f, 0.0f});
        f.Add(FlashKind::ShipExplosion, {10.2f, 0.0f, 0.0f});
        f.Add(FlashKind::Cannon, {10.0f, 0.1f, 0.0f});
        CHECK(f.Count() == 1);
        f.Update(0.0f, eye, 4);
        f.Update(0.04f, eye, 4);
        CHECK(lit(f) == 1 && out[0].range == ship_range);
        f.Add(FlashKind::Cannon, {10.0f, 0.0f, 0.0f}); // a later shot at the same place is a new flash
        CHECK(f.Count() == 2);
    }
    {
        // A broadside of 12 guns with cap 4: the 4 strongest at the camera light at once, no more; the cap keeps the
        // nearest, and when one of them drops out it fades (never a one-frame cut).
        FlashLights f;
        for (int gun = 0; gun < 12; ++gun)
            f.Add(FlashKind::Cannon, {2.0f + 3.0f * gun, 0.0f, 10.0f});
        f.Update(0.0f, eye, 4);
        CHECK(f.Lit() == 4);
        f.Update(0.016f, eye, 4);
        CHECK(lit(f) == 4);
        float nearest = 1e9f, farthest = 0.0f;
        for (const PointLight &l : out)
        {
            nearest = std::min(nearest, l.position[0]);
            farthest = std::max(farthest, l.position[0]);
        }
        CHECK(nearest == 2.0f && farthest == 11.0f);
        // A ship explosion close by takes a place in the cap: the weakest of the four fades over kCapFade.
        f.Add(FlashKind::ShipExplosion, {0.0f, 0.0f, 5.0f});
        f.Update(0.016f, eye, 4);
        CHECK(f.Lit() == 5 && lit(f) == 5); // the explosion and four guns, one of them fading out
        float faded = 1.0f;
        for (const PointLight &l : out)
            if (l.position[0] == 11.0f)
                faded = l.color[0] / (cannon.color[0] * FlashEnvelope(cannon, 0.032f));
        CHECK(faded > 0.6f && faded < 0.9f); // 1 - 16 ms / 80 ms
        f.Update(FlashLights::kCapFade, eye, 4);
        CHECK(lit(f) == 4 && f.Lit() == 4);
        bool explosion = false;
        for (const PointLight &l : out)
            explosion |= l.range == ship_range;
        CHECK(explosion);
    }
    {
        // Never more than the pool holds; a full pool replaces its weakest flash.
        FlashLights f;
        for (int i = 0; i < 50; ++i)
        {
            f.Add(FlashKind::Gunshot, {static_cast<float>(i), 0.0f, 0.0f});
            f.Update(0.001f, eye, 8);
        }
        CHECK(f.Count() == FlashLights::kCapacity);
        CHECK(f.Lit() <= 8 + 1);
    }
}

void CheckShadows()
{
    // A shadow takes the whole direct sun away (only the ambient stays); it fades as the sun sets.
    CHECK(SunShadowStrength(0.7f) == 1.0f && SunShadowStrength(0.125f) == 1.0f);
    CHECK(Near(SunShadowStrength(0.0625f), 0.5f, 1e-6f) && SunShadowStrength(0.0f) == 0.0f &&
          SunShadowStrength(-0.3f) == 0.0f);
    // The device classes' budget: none without shadows, a larger and softer map for the soft shadows.
    CHECK(SunShadowBudgetFor(ShadowQuality::Off).size == 0);
    CHECK(SunShadowBudgetFor(ShadowQuality::Low).size > 0 &&
          SunShadowBudgetFor(ShadowQuality::Low).size < SunShadowBudgetFor(ShadowQuality::Soft).size &&
          SunShadowBudgetFor(ShadowQuality::Low).static_taps < SunShadowBudgetFor(ShadowQuality::Soft).static_taps);

    using Redraw = SunLayerTracker::Redraw;
    const glm::vec3 sun{0.48f, 0.64f, 0.6f};
    const glm::vec3 focus{1100.0f, 5.0f, -640.0f};
    SunLayerTracker tracker;
    const auto first = tracker.Advance(sun, focus, 1024);
    CHECK(first.redraw == Redraw::First && tracker.valid());
    const SunLayers &layers = first.layers;
    CHECK(Near(layers.static_texel, 80.0f / 1024.0f, 1e-6f) && Near(layers.dynamic_texel, 60.0f / 1024.0f, 1e-6f));
    // The focus is at the centre of the static layer (within a texel), inside the depth range.
    const auto centre = layers.StaticCoord(focus);
    CHECK(Near(centre[0], 0.5f, 1.0f / 1024.0f) && Near(centre[1], 0.5f, 1.0f / 1024.0f));
    CHECK(Near(centre[2], 0.5f, 1e-3f)); // the anchor's plane is the depth range's middle
    // A caster 100 m up the sun ray: same texel, smaller depth, still inside.
    const auto nearer =
        layers.StaticCoord({focus[0] + sun[0] * 100.0f, focus[1] + sun[1] * 100.0f, focus[2] + sun[2] * 100.0f});
    CHECK(Near(nearer[0], centre[0], 1e-3f) && Near(nearer[1], centre[1], 1e-3f) && nearer[2] < centre[2] &&
          nearer[2] > 0.0f);

    // The camera stays in the band: the static layer is not drawn again, however many frames pass, and the whole
    // shadowed sphere stays inside both layers.
    int redraws = 0;
    for (int frame = 0; frame < 600; ++frame)
    {
        const float a = 0.05f * static_cast<float>(frame);
        const glm::vec3 at{focus[0] + 5.0f * std::cos(a), focus[1] + 2.0f * std::sin(0.3f * a),
                           focus[2] + 5.0f * std::sin(a)};
        const auto step = tracker.Advance(sun, at, 1024);
        redraws += step.redraw != Redraw::None ? 1 : 0;
        const auto k = step.layers.DynamicFromStatic();
        for (glm::vec3 offset : {glm::vec3{29.0f, 0.0f, 0.0f}, glm::vec3{0.0f, 0.0f, -29.0f},
                                 glm::vec3{-17.0f, 17.0f, 17.0f}, glm::vec3{0.0f, -29.0f, 0.0f}})
        {
            const auto c = step.layers.StaticCoord({at[0] + offset[0], at[1] + offset[1], at[2] + offset[2]});
            CHECK(c[0] > 0.0f && c[0] < 1.0f && c[1] > 0.0f && c[1] < 1.0f && c[2] > 0.0f && c[2] < 1.0f);
            const float du = c[0] * k[0] + k[1], dv = c[1] * k[0] + k[2];
            CHECK(du > 0.0f && du < 1.0f && dv > 0.0f && dv < 1.0f);
        }
        // The dynamic layer is centred on the focus (within a texel) and its uv comes from the static one's.
        const auto f = step.layers.StaticCoord(at);
        CHECK(Near(f[0] * k[0] + k[1], 0.5f, 1.5f / 1024.0f) && Near(f[1] * k[0] + k[2], 0.5f, 1.5f / 1024.0f));
    }
    CHECK(redraws == 0);
    // A sun that moved less than the step: still nothing. More, by one jump: drawn again along it, nothing blended.
    const auto tilted = [](glm::vec3 v, float degrees) {
        return glm::normalize(glm::vec3{v[0] + glm::radians(degrees), v[1], v[2]});
    };
    CHECK(tracker.Advance(tilted(sun, 0.4f * kSunStepDegrees), focus, 1024).redraw == Redraw::None);
    const glm::vec3 far_sun = tilted(sun, 0.6f);
    const auto stepped = tracker.Advance(far_sun, focus, 1024);
    CHECK(stepped.redraw == Redraw::Jump && stepped.slot == 0 && !stepped.layers.pair &&
          Near(stepped.layers.still_sun[0][0], far_sun[0], 1e-6f) && stepped.layers.blend == 0.0f);
    CHECK(tracker.Advance(far_sun, focus, 1024).redraw == Redraw::None);
    // Leaving the band: drawn again around the new place, along the same sun; then quiet again.
    const glm::vec3 away{focus[0] + 14.0f, focus[1], focus[2] + 9.0f};
    const auto left = tracker.Advance(far_sun, away, 1024);
    CHECK(left.redraw == Redraw::Band && Near(left.layers.still_sun[0][0], far_sun[0], 1e-6f) &&
          Near(left.layers.still_sun[0][2], far_sun[2], 1e-6f));
    CHECK(Near(left.layers.StaticCoord(away)[0], 0.5f, 1.0f / 1024.0f));
    CHECK(tracker.Advance(far_sun, away, 1024).redraw == Redraw::None);
    // Along the sun too (a climb): the depth range is anchored like the square.
    const glm::vec3 up_sun{away[0] + far_sun[0] * 11.0f, away[1] + far_sun[1] * 11.0f, away[2] + far_sun[2] * 11.0f};
    CHECK(tracker.Advance(far_sun, up_sun, 1024).redraw == Redraw::Band);
    // A direction a little off unit length (the weather's, a D3D light's) is not a step.
    CHECK(tracker.Advance({far_sun[0] * 0.9999f, far_sun[1] * 0.9999f, far_sun[2] * 0.9999f}, up_sun, 1024).redraw ==
          Redraw::None);
    // The sea's wider region: its own layers, both wider; the land's again when the place has still geometry.
    {
        const auto sea = tracker.Advance(far_sun, up_sun, 1024, kSunShadowRadiusSea, 0.0f, SunStill::None);
        CHECK(sea.redraw == Redraw::First && Near(sea.layers.dynamic_texel, 90.0f / 1024.0f, 1e-6f));
        const auto edge =
            sea.layers.StaticCoord({up_sun[0] + sea.layers.right[0] * 44.0f, up_sun[1] + sea.layers.right[1] * 44.0f,
                                    up_sun[2] + sea.layers.right[2] * 44.0f});
        const auto ks = sea.layers.DynamicFromStatic();
        CHECK(edge[0] * ks[0] + ks[1] > 0.0f &&
              edge[0] * ks[0] + ks[1] < 1.0f); // 44 m off the ship is inside the dynamic layer
        // Nothing still to draw: the moving casters' direction is the sun's in every frame, and nothing is drawn.
        glm::vec3 moving = far_sun;
        for (int frame = 0; frame < 50; ++frame)
        {
            moving = tilted(moving, 0.3f * kSunStepDegrees);
            const auto at_sea = tracker.Advance(moving, up_sun, 1024, kSunShadowRadiusSea, 0.0f, SunStill::None);
            CHECK(at_sea.slot < 0 && !at_sea.layers.pair);
            const glm::vec2 d = at_sea.layers.DynamicSlant() - at_sea.layers.Slant(moving);
            CHECK(std::fabs(d[0]) < 1e-5f && std::fabs(d[1]) < 1e-5f);
        }
        CHECK(tracker.Advance(far_sun, up_sun, 1024).redraw == Redraw::First);
    }
    // Invalidated (new geometry, device) or another size: drawn again.
    tracker.Invalidate();
    CHECK(tracker.Advance(far_sun, up_sun, 1024).redraw == Redraw::First);
    CHECK(tracker.Advance(far_sun, up_sun, 2048).redraw == Redraw::First);

    // Time flowing over a place with still casters: one still slot at most per frame; the second slot exists from
    // the first step on; what the receivers see (the slots blended, the moving casters' direction) moves on by about
    // the sun's motion of a frame, never by a step, and trails the sun by about one step. A caster 10 m up the sun
    // casts its shadow on the ground, whose uv in the blended slots moves by a fraction of a texel per frame.
    {
        SunLayerTracker flowing;
        const float per_frame = 0.07f * kSunStepDegrees;
        glm::vec3 now = sun;
        auto frame = flowing.Advance(now, focus, 2048);
        CHECK(frame.redraw == Redraw::First && !frame.layers.pair);
        const glm::vec3 ground{focus[0] + 3.0f, focus[1] - 1.0f, focus[2] - 2.0f};
        const auto shadow_uv = [&ground](const SunLayers &l, glm::vec3 shown) {
            // The ground point under a caster 10 m up the shown direction: the slots' uv of the caster, blended.
            const glm::vec3 caster = ground + 10.0f * shown;
            glm::vec3 c0 = l.StillCoord(caster, 0), c1 = l.StillCoord(caster, l.pair ? 1 : 0);
            return glm::mix(glm::vec2(c0), glm::vec2(c1), l.blend);
        };
        const auto degrees_apart = [](glm::vec3 a, glm::vec3 b) {
            return glm::degrees(2.0f * std::asin(std::min(0.5f * glm::length(a - b), 1.0f)));
        };
        const auto shown_of = [](const SunLayers &l) {
            const glm::vec2 s = l.DynamicSlant();
            return glm::normalize(-(l.forward + s[0] * l.right + s[1] * l.up));
        };
        glm::vec3 shown = shown_of(frame.layers);
        glm::vec2 uv = shadow_uv(frame.layers, shown);
        int still_draws = 0, pairs = 0, suns = 0;
        float worst_move = 0.0f, worst_lag = 0.0f;
        float travelled = 0.0f, fastest = 0.0f;
        for (int f = 0; f < 3000; ++f) // about 9 degrees: the basis turns once
        {
            const glm::vec3 last = now;
            now = tilted(now, per_frame);
            travelled += degrees_apart(now, last);
            fastest = std::max(fastest, degrees_apart(now, last));
            frame = flowing.Advance(now, focus, 2048);
            still_draws += frame.slot >= 0 ? 1 : 0;
            pairs += frame.redraw == Redraw::Pair ? 1 : 0;
            suns += frame.redraw == Redraw::Sun ? 1 : 0;
            CHECK(frame.redraw != Redraw::Jump && frame.redraw != Redraw::First);
            const glm::vec3 next = shown_of(frame.layers);
            worst_move = std::max(worst_move, degrees_apart(next, shown));
            worst_lag = std::max(worst_lag, degrees_apart(next, now));
            // The same ground point's shadow, read through this frame's layers, against the last frame's.
            if (frame.redraw != Redraw::Band && frame.redraw != Redraw::Turn)
            {
                const glm::vec2 moved = (shadow_uv(frame.layers, next) - uv) * 2048.0f;
                CHECK(std::fabs(moved[0]) < 0.5f && std::fabs(moved[1]) < 0.5f);
            }
            shown = next;
            uv = shadow_uv(frame.layers, shown);
        }
        CHECK(frame.layers.pair && pairs == 1);
        std::printf("sun layers, time flowing: %.2f degrees in 3000 frames, %d steps, %d still draws; the shown "
                    "direction moved at most %.4f degrees a frame (the sun %.4f), trailed it by at most %.3f\n",
                    travelled, suns, still_draws, worst_move, fastest, worst_lag);
        // A step per kSunStepDegrees but for the pair's and the turn's (each holds what is shown a frame or two).
        CHECK(suns >= int(travelled / kSunStepDegrees) - 6 && still_draws <= suns + 4);
        CHECK(worst_move < 2.0f * fastest);
        CHECK(worst_lag < kSunStepDegrees + 4.0f * fastest);
        // Time stops inside a step: nothing is drawn, the picture holds.
        const auto held = flowing.Advance(now, focus, 2048);
        CHECK(held.slot < 0 && Near(held.layers.blend, frame.layers.blend, 1e-6f));
        // The region leaves its band: drawn along what is shown, not along the sun: no jump of the shadows.
        const glm::vec3 before = shown_of(held.layers);
        const auto moved = flowing.Advance(now, {focus[0] + 14.0f, focus[1], focus[2]}, 2048);
        CHECK(moved.redraw == Redraw::Band && moved.slot == 0);
        CHECK(degrees_apart(shown_of(moved.layers), before) < 1e-3f);
        // Every frame: slot 0 along the sun in every frame, no second slot.
        SunLayerTracker every;
        glm::vec3 e = sun;
        for (int f = 0; f < 20; ++f)
        {
            e = tilted(e, per_frame);
            const auto ef = every.Advance(e, focus, 2048, kSunShadowRadius, 0.0f, SunStill::EveryFrame);
            CHECK(ef.slot == 0 && !ef.layers.pair && Near(ef.layers.still_sun[0][0], e[0], 1e-6f));
            const glm::vec2 d = ef.layers.DynamicSlant();
            CHECK(std::fabs(d[0]) < 1e-5f && std::fabs(d[1]) < 1e-5f);
        }
    }

    // Texel snapping: a small camera move shifts neither layer by a fraction of a texel.
    const auto before = tracker.Advance(far_sun, up_sun, 2048);
    const auto after = tracker.Advance(far_sun, {up_sun[0] + 0.013f, up_sun[1], up_sun[2] + 0.021f}, 2048);
    const glm::vec3 probe{up_sun[0] - 10.0f, up_sun[1] - 2.0f, up_sun[2] + 5.0f};
    const auto kb = before.layers.DynamicFromStatic(), ka = after.layers.DynamicFromStatic();
    const auto cb = before.layers.StaticCoord(probe), ca = after.layers.StaticCoord(probe);
    CHECK(cb == ca); // the static layer did not move at all
    const float shift_u = ((ca[0] * ka[0] + ka[1]) - (cb[0] * kb[0] + kb[1])) * 2048.0f;
    const float shift_v = ((ca[1] * ka[0] + ka[2]) - (cb[1] * kb[0] + kb[2])) * 2048.0f;
    CHECK(Near(shift_u, std::round(shift_u), 3e-2f) && Near(shift_v, std::round(shift_v), 3e-2f));
    // The projections agree with the coordinates: clip of the view * projection is the uv.
    {
        const auto view = before.layers.View(), proj = before.layers.StillProjection(0),
                   dyn = before.layers.DynamicProjection();
        float l[3], c[3], d[3];
        for (int j = 0; j < 3; ++j)
            l[j] = probe[0] * view[j] + probe[1] * view[4 + j] + probe[2] * view[8 + j] + view[12 + j];
        for (int j = 0; j < 3; ++j)
        {
            c[j] = l[0] * proj[j] + l[1] * proj[4 + j] + l[2] * proj[8 + j] + proj[12 + j];
            d[j] = l[0] * dyn[j] + l[1] * dyn[4 + j] + l[2] * dyn[8 + j] + dyn[12 + j];
        }
        CHECK(Near(0.5f + 0.5f * c[0], cb[0], 1e-4f) && Near(0.5f - 0.5f * c[1], cb[1], 1e-4f) &&
              Near(c[2], cb[2], 1e-4f));
        CHECK(Near(0.5f + 0.5f * d[0], cb[0] * kb[0] + kb[1], 1e-4f) &&
              Near(0.5f - 0.5f * d[1], cb[1] * kb[0] + kb[2], 1e-4f));
        // A camera-relative world gives the same light space.
        const glm::vec3 origin{1000.0f, 0.0f, -600.0f};
        const auto relative = before.layers.View(origin);
        const glm::vec3 p{probe[0] - origin[0], probe[1] - origin[1], probe[2] - origin[2]};
        for (int j = 0; j < 3; ++j)
            CHECK(Near(p[0] * relative[j] + p[1] * relative[4 + j] + p[2] * relative[8 + j] + relative[12 + j], l[j],
                       2e-3f));
    }
    // Slanted layers: each slot's projection agrees with its coordinate, a caster up its own sun ray falls on the same
    // texel, and the dynamic layer's projection is the blend's slant of the static coordinate, scaled.
    {
        SunLayers l = before.layers;
        l.pair = true;
        l.still_sun = {tilted(far_sun, 2.0f), tilted(far_sun, -1.5f)};
        l.blend = 0.3f;
        const auto clip_of = [&l](const std::array<float, 16> &proj, glm::vec3 p) {
            const auto view = l.View();
            float lv[3], c[3];
            for (int j = 0; j < 3; ++j)
                lv[j] = p[0] * view[j] + p[1] * view[4 + j] + p[2] * view[8 + j] + view[12 + j];
            for (int j = 0; j < 3; ++j)
                c[j] = lv[0] * proj[j] + lv[1] * proj[4 + j] + lv[2] * proj[8 + j] + proj[12 + j];
            return glm::vec3{0.5f + 0.5f * c[0], 0.5f - 0.5f * c[1], c[2]};
        };
        for (int slot = 0; slot < 2; ++slot)
        {
            const glm::vec3 c = clip_of(l.StillProjection(slot), probe), expect = l.StillCoord(probe, slot);
            CHECK(Near(c[0], expect[0], 1e-4f) && Near(c[1], expect[1], 1e-4f) && Near(c[2], expect[2], 1e-4f));
            const glm::vec3 up_ray = l.StillCoord(probe + 60.0f * l.still_sun[size_t(slot)], slot);
            CHECK(Near(up_ray[0], expect[0], 1e-4f) && Near(up_ray[1], expect[1], 1e-4f) && up_ray[2] < expect[2]);
        }
        const glm::vec3 d = clip_of(l.DynamicProjection(), probe), c = l.StaticCoord(probe);
        const glm::vec2 slanted = glm::vec2(c) + (c[2] - 0.5f) * l.UvSlant(l.DynamicSlant());
        const glm::vec3 k = l.DynamicFromStatic();
        CHECK(Near(d[0], slanted[0] * k[0] + k[1], 1e-4f) && Near(d[1], slanted[1] * k[0] + k[2], 1e-4f));
        l.far_half = 110.0f; // the far layer: its slot's uv scaled about the anchor
        const glm::vec3 f = clip_of(l.FarProjection(1), probe), still = l.StillCoord(probe, 1);
        CHECK(Near(f[0], (still[0] - 0.5f) * l.FarFromStatic() + 0.5f, 1e-4f) &&
              Near(f[1], (still[1] - 0.5f) * l.FarFromStatic() + 0.5f, 1e-4f));
    }
    // The place's map: every ground point inside, with a margin; casters up to the reach towards the sun.
    {
        std::vector<glm::vec3> ground;
        for (int i = 0; i < 200; ++i)
            ground.push_back({-120.0f + 1.7f * static_cast<float>(i), 2.0f + 0.01f * static_cast<float>(i % 17),
                              40.0f + 90.0f * std::sin(0.37f * static_cast<float>(i))});
        const SunPlace place = ComputeSunPlace(sun, ground, 300.0f, 2048);
        for (const glm::vec3 &p : ground)
        {
            const auto c = place.Coord(p);
            CHECK(c[0] > 2.0f / 2048.0f && c[0] < 1.0f - 2.0f / 2048.0f && c[1] > 2.0f / 2048.0f &&
                  c[1] < 1.0f - 2.0f / 2048.0f);
            CHECK(c[2] > 0.0f && c[2] < 1.0f);
            const auto up_ray = place.Coord({p[0] + sun[0] * 250.0f, p[1] + sun[1] * 250.0f, p[2] + sun[2] * 250.0f});
            CHECK(Near(up_ray[0], c[0], 1e-3f) && Near(up_ray[1], c[1], 1e-3f) && up_ray[2] > 0.0f && up_ray[2] < c[2]);
            CHECK(place.Reaches(p, 0.0f));
        }
        CHECK(!place.Reaches({5000.0f, 0.0f, 5000.0f}, 50.0f));
        // The view and projection agree with Coord, also in a camera-relative world.
        const glm::vec3 origin{-100.0f, 0.0f, 50.0f}, p = ground[77];
        const auto view = place.View(origin), proj = place.Projection();
        float l[3], c[3];
        for (int j = 0; j < 3; ++j)
            l[j] = (p[0] - origin[0]) * view[j] + (p[1] - origin[1]) * view[4 + j] + (p[2] - origin[2]) * view[8 + j] +
                   view[12 + j];
        for (int j = 0; j < 3; ++j)
            c[j] = l[0] * proj[j] + l[1] * proj[4 + j] + l[2] * proj[8 + j] + proj[12 + j];
        const auto expect = place.Coord(p);
        CHECK(Near(0.5f + 0.5f * c[0], expect[0], 1e-4f) && Near(0.5f - 0.5f * c[1], expect[1], 1e-4f) &&
              Near(c[2], expect[2], 1e-4f));
    }
    // A sun straight overhead is a valid direction.
    SunLayerTracker zenith;
    const auto top = zenith.Advance({0.0f, 1.0f, 0.0f}, focus, 1024);
    CHECK(Near(top.layers.StaticCoord(focus)[0], 0.5f, 1.0f / 1024.0f));
}
// Decodes texel (x, y) of mip `mip` into a unit normal.
glm::vec3 NormalAt(const NormalMap &map, int mip, int x, int y)
{
    size_t offset = 0;
    int w = map.width, h = map.height;
    for (int m = 0; m < mip; ++m)
    {
        offset += static_cast<size_t>(w) * h * 2;
        w = std::max(w / 2, 1);
        h = std::max(h / 2, 1);
    }
    const float nx = map.rg[offset + (static_cast<size_t>(y) * w + x) * 2] / 255.0f * 2.0f - 1.0f;
    const float ny = map.rg[offset + (static_cast<size_t>(y) * w + x) * 2 + 1] / 255.0f * 2.0f - 1.0f;
    return {nx, ny, std::sqrt(std::max(1.0f - nx * nx - ny * ny, 0.0f))};
}

// Grey RGBA texels from heights.
std::vector<uint8_t> Grey(const std::vector<uint8_t> &heights)
{
    std::vector<uint8_t> rgba;
    for (uint8_t h : heights)
        rgba.insert(rgba.end(), {h, h, h, 255});
    return rgba;
}

NormalMap Derive(const std::vector<uint8_t> &heights, int width, int height, const NormalMapOptions &options)
{
    return DeriveNormalMap(Grey(heights), width, height, options);
}

void CheckNormalMaps()
{
    const int n = 64;
    NormalMapOptions options;
    options.strength = 4.0f;
    options.pre_blur = false;

    // A flat height field: every normal points straight out, at every mip.
    const std::vector<uint8_t> flat(n * n, 77);
    const NormalMap level = Derive(flat, n, n, options);
    CHECK(level.width == n && level.height == n && level.mip_count == 7);
    size_t texels = 0;
    for (int s = n; s >= 1; s /= 2)
        texels += static_cast<size_t>(s) * s;
    CHECK(level.rg.size() == texels * 2);
    CHECK(std::all_of(level.rg.begin(), level.rg.end(), [](uint8_t v) { return v == 128; }));

    // A ramp along u: slope = strength / width per texel, the normal leans against the slope, y stays 0.
    std::vector<uint8_t> ramp(n * n);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            ramp[y * n + x] = static_cast<uint8_t>(x * 255 / (n - 1));
    options.wrap = false;
    const NormalMap slope = Derive(ramp, n, n, options);
    const float expected = 4.0f / (n - 1); // dh/du in texels, times strength
    const auto mid = NormalAt(slope, 0, n / 2, n / 2);
    CHECK(Near(mid[0] / mid[2], -expected, 0.012f) && Near(mid[1], 0.0f, 0.01f));
    // Mips keep the world-space slope: two levels down the lean is the same.
    const auto coarse = NormalAt(slope, 2, n / 8, n / 8);
    CHECK(Near(coarse[0] / coarse[2], -expected, 0.012f) && Near(coarse[1], 0.0f, 0.01f));
    // Rotated ramp: the lean follows v instead.
    std::vector<uint8_t> ramp_v(n * n);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            ramp_v[y * n + x] = ramp[x * n + y];
    const auto mid_v = NormalAt(Derive(ramp_v, n, n, options), 0, n / 2, n / 2);
    CHECK(Near(mid_v[1] / mid_v[2], -expected, 0.012f) && Near(mid_v[0], 0.0f, 0.01f));

    // A cone: normals point away from the apex, with equal lean all around.
    std::vector<uint8_t> cone(n * n);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            cone[y * n + x] =
                static_cast<uint8_t>(std::clamp(255.0f - 6.0f * std::hypot(x - 31.5f, y - 31.5f), 0.0f, 255.0f));
    const NormalMap hill = Derive(cone, n, n, options);
    for (int i = 0; i < 16; ++i)
    {
        const float angle = 0.3927f * i;
        const int x = static_cast<int>(std::lround(31.5f + 14.0f * std::cos(angle))),
                  y = static_cast<int>(std::lround(31.5f + 14.0f * std::sin(angle)));
        const auto normal = NormalAt(hill, 0, x, y);
        const float lean = std::hypot(normal[0], normal[1]) / normal[2];
        CHECK(Near(lean, 4.0f * 6.0f / 255.0f, 0.02f));
        CHECK(normal[0] * std::cos(angle) + normal[1] * std::sin(angle) > 0.9f * std::hypot(normal[0], normal[1]));
    }

    // A sine that tiles: analytic slope everywhere, and the wrap seam is as smooth as the inside.
    std::vector<uint8_t> wave(n * n);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            wave[y * n + x] =
                static_cast<uint8_t>(std::lround(127.5f + 100.0f * std::sin(6.2831853f * 2.0f * (x + 0.5f) / n)));
    options.wrap = true;
    const NormalMap tiled = Derive(wave, n, n, options);
    for (int x = 0; x < n; ++x)
    {
        const float slope_here =
            4.0f * (100.0f / 255.0f) * (6.2831853f * 2.0f / n) * std::cos(6.2831853f * 2.0f * (x + 0.5f) / n);
        const auto normal = NormalAt(tiled, 0, x, 5);
        CHECK(Near(normal[0] / normal[2], -slope_here, 0.012f));
    }
    CHECK(std::abs(tiled.rg[0] - tiled.rg[(n - 1) * 2]) <= std::abs(tiled.rg[2 * 10] - tiled.rg[2 * 11]) + 1);
    // Without wrapping the same texture has an edge: the border normal differs from the wrapped one.
    options.wrap = false;
    CHECK(Derive(wave, n, n, options).rg[0] != tiled.rg[0]);
    options.wrap = true;

    // The pre-blur softens DXT block noise: the steps between 4x4 blocks give smaller peak slopes.
    std::vector<uint8_t> blocky(n * n);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            blocky[y * n + x] = static_cast<uint8_t>(128 + 6 * ((((x / 4) * 7 + (y / 4) * 13) % 5) - 2));
    const auto peak = [&](bool blur) {
        NormalMapOptions o = options;
        o.strength = 8.0f;
        o.pre_blur = blur;
        const NormalMap map = Derive(blocky, n, n, o);
        int worst = 0;
        for (int i = 0; i < n * n * 2; ++i)
            worst = std::max(worst, std::abs(map.rg[i] - 128));
        return worst;
    };
    CHECK(peak(false) > 8 && peak(true) * 10 <= peak(false) * 8);

    // Deterministic and cacheable: same input, same bytes; the key changes with every option.
    CHECK(Derive(cone, n, n, options).rg == Derive(cone, n, n, options).rg);
    NormalMapOptions other = options;
    other.strength = 2.0f;
    CHECK(NormalMapCacheKey(options) == NormalMapCacheKey(options) &&
          NormalMapCacheKey(options) != NormalMapCacheKey(other));
    other = options;
    other.pre_blur = !options.pre_blur;
    CHECK(NormalMapCacheKey(options) != NormalMapCacheKey(other));
    // Non-square textures and bad input.
    const NormalMap strip = Derive(std::vector<uint8_t>(256 * 64, 10), 256, 64, options);
    CHECK(strip.mip_count == 9 &&
          strip.rg.size() == 2u * (256 * 64 + 128 * 32 + 64 * 16 + 32 * 8 + 16 * 4 + 8 * 2 + 4 + 2 + 1));
    CHECK(Derive(flat, n, n + 1, options).rg.empty());

    // The size cap: a 256 x 64 texture with max_size 64 is derived at 64 x 16, and DropTopMips trims a chain.
    NormalMapOptions capped = options;
    capped.max_size = 64;
    int w = 0, h = 0;
    NormalMapSize(256, 64, capped, w, h);
    CHECK(w == 64 && h == 16);
    NormalMap small = Derive(std::vector<uint8_t>(256 * 64, 10), 256, 64, capped);
    CHECK(small.width == 64 && small.height == 16 && small.mip_count == 7 && small.rg.size() == NormalMapBytes(64, 16));
    NormalMap trimmed = strip;
    DropTopMips(trimmed, 32);
    CHECK(trimmed.width == 32 && trimmed.height == 8 && trimmed.mip_count == 6 &&
          trimmed.rg.size() == NormalMapBytes(32, 8));
    CHECK(std::equal(trimmed.rg.begin(), trimmed.rg.end(),
                     strip.rg.end() - static_cast<std::ptrdiff_t>(trimmed.rg.size())));
    // EAC RG11 sizes: 16 bytes per 4x4 block, at least one block per level; DropTopMips keeps the right tail.
    CHECK(NormalMapLevelBytes(NormalMapFormat::EacRg11, 256, 64) == 64u * 16 * 16 &&
          NormalMapLevelBytes(NormalMapFormat::EacRg11, 2, 1) == 16);
    CHECK(NormalMapBytes(4, 4, NormalMapFormat::EacRg11) == 3 * 16);
    NormalMap eac{256, 64, 9, NormalMapFormat::EacRg11,
                  std::vector<uint8_t>(NormalMapBytes(256, 64, NormalMapFormat::EacRg11))};
    for (size_t i = 0; i < eac.rg.size(); ++i)
        eac.rg[i] = static_cast<uint8_t>(i * 7);
    NormalMap eac_trimmed = eac;
    DropTopMips(eac_trimmed, 64);
    CHECK(eac_trimmed.width == 64 && eac_trimmed.mip_count == 7 &&
          eac_trimmed.rg.size() == NormalMapBytes(64, 16, NormalMapFormat::EacRg11));
    CHECK(std::equal(eac_trimmed.rg.begin(), eac_trimmed.rg.end(),
                     eac.rg.end() - static_cast<std::ptrdiff_t>(eac_trimmed.rg.size())));
    other = options;
    other.max_size = 512;
    CHECK(NormalMapCacheKey(options) != NormalMapCacheKey(other));
}

// Height maps at a lower preset's size keep their relief.
void CheckHeightMapSizes()
{
    // A lower preset derives a smaller map with the same relief: a 2048-wide stripe pattern derived at
    // 512 leans like the 1024 map (the strength is given at kNormalMapReferenceSize).
    const int big = 2048;
    std::vector<uint8_t> stripes(static_cast<size_t>(big) * 8 * 4);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < big; ++x)
        {
            const uint8_t v = static_cast<uint8_t>(std::lround(127.5f + 100.0f * std::sin(6.2831853f * x / 64.0f)));
            uint8_t *t = &stripes[(static_cast<size_t>(y) * big + x) * 4];
            t[0] = t[1] = t[2] = v;
            t[3] = 255;
        }
    NormalMapOptions full = HeightMapOptions(), half = HeightMapOptions();
    full.strength = half.strength = 7.0f;
    full.max_size = 1024;
    half.max_size = 512;
    const NormalMap at_full = DeriveNormalMap(stripes, big, 8, full), at_half = DeriveNormalMap(stripes, big, 8, half);
    CHECK(at_full.width == 1024 && at_half.width == 512);
    float lean_full = 0.0f, lean_half = 0.0f;
    for (int x = 0; x < 1024; ++x)
        lean_full = std::max(lean_full, std::fabs(NormalAt(at_full, 0, x, 1)[0]));
    for (int x = 0; x < 512; ++x)
        lean_half = std::max(lean_half, std::fabs(NormalAt(at_half, 0, x, 1)[0]));
    CHECK(lean_full > 0.1f && Near(lean_half, lean_full, 0.1f * lean_full));
}

// The relief models around their inference (a stand-in `infer`): the wrapped colour input, the crop, the axes, the
// mips; the relief store.
void CheckReliefModel()
{
    // A 4x2 map from an 8x4 texture: the input is the colour box-halved, wrap-padded by kReliefModelPad, three planes.
    std::vector<uint8_t> rgba(8 * 4 * 4);
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 8; ++x)
        {
            uint8_t *t = &rgba[(static_cast<size_t>(y) * 8 + x) * 4];
            t[0] = static_cast<uint8_t>(x * 30), t[1] = static_cast<uint8_t>(y * 60), t[2] = 255, t[3] = 255;
        }
    const int mw = 4, mh = 2, pw = mw + 2 * kReliefModelPad, ph = mh + 2 * kReliefModelPad;
    const std::vector<float> input = ReliefModelInput(rgba, 8, 4, mw, mh);
    const size_t plane = static_cast<size_t>(pw) * ph;
    CHECK(input.size() == plane * 3);
    // The map's texel (0, 0) averages the texture's 2x2 block; the padding repeats the map (the texel kReliefModelPad
    // left of the first column is the last one).
    const auto at = [&](int c, int x, int y) {
        return input[c * plane + static_cast<size_t>(y + kReliefModelPad) * pw + x + kReliefModelPad];
    };
    CHECK(Near(at(0, 0, 0), (0 + 30) / 2.0f / 255.0f, 1e-5f) && Near(at(1, 0, 0), (0 + 60) / 2.0f / 255.0f, 1e-5f) &&
          Near(at(2, 0, 0), 1.0f, 1e-6f));
    CHECK(at(0, -1, 0) == at(0, mw - 1, 0) && at(1, 0, -1) == at(1, 0, mh - 1) &&
          at(0, -kReliefModelPad, 0) == at(0, 0, 0));
    // Run: the stand-in returns a function of each padded texel; the crop takes the map's own texels back.
    int calls = 0;
    const std::vector<float> planes =
        ReliefModelRun(input, mw, mh, [&](const float *image, int iw, int ih, float *out) {
            ++calls;
            CHECK(iw == pw && ih == ph);
            for (size_t i = 0; i < plane * 3; ++i)
                out[i] = 0.5f + 0.5f * image[i];
            return true;
        });
    CHECK(calls == 1 && planes.size() == static_cast<size_t>(mw) * mh * 3 &&
          Near(planes[0], 0.5f + 0.5f * at(0, 0, 0), 1e-6f));
    CHECK(ReliefModelRun(input, mw, mh, [](const float *, int, int, float *) { return false; }).empty());
    // Normals: the planes' 2 v - 1, unit, in our axes; height: the planes' mean.
    std::vector<float> p(static_cast<size_t>(mw) * mh * 3);
    for (size_t t = 0; t < static_cast<size_t>(mw) * mh; ++t)
        p[t] = 0.75f, p[mw * mh + t] = 0.5f, p[2 * mw * mh + t] = 1.0f; // (0.5, 0, 1): tilted to +u
    const std::vector<float> n = ReliefModelNormals(p, mw, mh), h = ReliefModelHeight(p, mw, mh);
    CHECK(Near(n[0], 0.5f / std::sqrt(1.25f), 1e-5f) && Near(n[1], 0.0f, 1e-6f) &&
          Near(n[2], 1.0f / std::sqrt(1.25f), 1e-5f));
    CHECK(Near(h[0], 0.75f, 1e-6f));

    // The map: mips down to 1x1, the top mip the model's own normals (no rescale), tilts never above 0.99.
    const int w = 300, hh = 170;
    std::vector<float> normals(static_cast<size_t>(w) * hh * 3);
    for (size_t t = 0; t < normals.size() / 3; ++t)
    {
        const float x = 0.3f * static_cast<float>(t % 7) / 7.0f, y = -0.2f;
        const float l = std::sqrt(x * x + y * y + 0.25f);
        normals[t * 3] = x / l, normals[t * 3 + 1] = y / l, normals[t * 3 + 2] = 0.5f / l;
    }
    const NormalMap map = NormalMapOfNormals(normals, w, hh);
    CHECK(map.width == w && map.height == hh && map.mip_count == 9 && map.rg.size() == NormalMapBytes(w, hh));
    float off = 0.0f;
    for (size_t t = 0; t < static_cast<size_t>(w) * hh; ++t)
        for (int c = 0; c < 2; ++c)
            off = std::max(off, std::fabs(map.rg[t * 2 + c] / 255.0f * 2 - 1 - normals[t * 3 + c]));
    CHECK(off < 0.01f);
    std::vector<float> flat_out(normals.size());
    for (size_t t = 0; t < flat_out.size(); t += 3)
        flat_out[t] = 1.0f; // lying flat: x = 1, z = 0
    const NormalMap steep = NormalMapOfNormals(flat_out, w, hh);
    for (size_t i = 0; i < steep.rg.size(); i += 2)
    {
        const float x = steep.rg[i] / 255.0f * 2 - 1, y = steep.rg[i + 1] / 255.0f * 2 - 1;
        CHECK(std::sqrt(x * x + y * y) <= 1.0f);
    }

    // Probe levels: the first level no larger than 64 px, none below a 4x4 block.
    CHECK(ReliefProbeLevel(1024, 512, 11) == 4 && ReliefProbeLevel(64, 64, 7) == 0 &&
          ReliefProbeLevel(512, 4, 8) == -1);
    // Few mips (the decks' 512 textures have three): the smallest level is the probe.
    CHECK(ReliefProbeLevel(256, 256, 1) == 0 && ReliefProbeLevel(512, 256, 3) == 2 &&
          ReliefProbeLevel(512, 512, 3) == 2);
    // Keys follow the path, the probe bytes and the method.
    const uint8_t probe[4] = {1, 2, 3, 4};
    const uint64_t stone = ReliefMethod(ReliefClass::Stone, true);
    const uint64_t key = ReliefKey("a/b", probe, 4, 4, stone, kReliefMapSize);
    const uint8_t other[4] = {1, 2, 3, 5};
    CHECK(key == ReliefKey("a/b", probe, 4, 4, stone, kReliefMapSize));
    CHECK(key != ReliefKey("a/c", probe, 4, 4, stone, kReliefMapSize));
    CHECK(key != ReliefKey("a/b", other, 4, 4, stone, kReliefMapSize));
    CHECK(key != ReliefKey("a/b", probe, 4, 4, ReliefMethod(ReliefClass::HeightMap, true), kReliefMapSize));
    // A map without its height has a method of its own: neither stands in for the other. The grey height maps have one.
    CHECK(ReliefMethod(ReliefClass::Stone, false) != stone && ReliefMethod(ReliefClass::Stone, false) != 0 &&
          key != ReliefKey("a/b", probe, 4, 4, ReliefMethod(ReliefClass::Stone, false), kReliefMapSize) &&
          ReliefMethod(ReliefClass::HeightMap, false) == ReliefMethod(ReliefClass::HeightMap, true));
    // The method covers what makes the map: PBRify's maps (one method for every colour class), the derivation of height
    // maps, the models, the material's height and gloss and the version.
    CHECK(ReliefMethod(ReliefClass::None, true) == 0);
    CHECK(ReliefMethod(ReliefClass::Metal, true) == ReliefMethod(ReliefClass::Stone, true) &&
          ReliefMethod(ReliefClass::Metal, true) !=
              ReliefMethod(ReliefClass::HeightMap, true)); // every colour class has a height
    for (const ReliefClass colour :
         {ReliefClass::Stone, ReliefClass::Wood, ReliefClass::Building, ReliefClass::Plaster})
        CHECK(ReliefMethod(colour, true) == ReliefMethod(ReliefClass::Stone, true) &&
              ReliefMethod(colour, true) != ReliefMethod(ReliefClass::HeightMap, true));
    // The gloss maps' method: the version, the roughness network, the class.
    CHECK(GlossMethod(GlossClass::Metal) != GlossMethod(GlossClass::Glass));

    // The store: a written map reads back; a damaged file is deleted and reported.
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "storm_fx_relief_check";
    std::filesystem::remove_all(dir);
    NormalMap eac{8, 4, 4, NormalMapFormat::EacRg11,
                  std::vector<uint8_t>(NormalMapBytes(8, 4, NormalMapFormat::EacRg11), 7)};
    CHECK(!HasReliefMap(dir, key) && !ReadReliefMap(dir, key));
    CHECK(WriteReliefMap(dir, key, eac) && HasReliefMap(dir, key));
    const std::optional<NormalMap> back = ReadReliefMap(dir, key);
    CHECK(back && back->width == 8 && back->height == 4 && back->mip_count == 4 &&
          back->format == NormalMapFormat::EacRg11 && back->rg == eac.rg);
    // With the material texture: it and its depth read back.
    eac.material.assign(eac.rg.size(), 9);
    eac.depth = 6.5f;
    eac.trust_coverage = 0.25f;
    CHECK(WriteReliefMap(dir, key, eac));
    const std::optional<NormalMap> with_material = ReadReliefMap(dir, key);
    CHECK(with_material && with_material->rg == eac.rg && with_material->material == eac.material &&
          with_material->depth == 6.5f && with_material->trust_coverage == 0.25f);
    std::filesystem::resize_file(ReliefFile(dir, key), 40);
    std::string error;
    CHECK(!ReadReliefMap(dir, key, &error) && !error.empty() && !HasReliefMap(dir, key));
    // Force rename to fail after the complete temporary file was written. Cleanup succeeds, but publication must
    // still report failure and leave the obstructing target intact (both APIs share WriteMapFile).
    for (const bool gloss : {false, true})
    {
        const auto blocked = gloss ? GlossFile(dir, key + 1) : ReliefFile(dir, key + 1);
        std::filesystem::create_directories(blocked / "occupied");
        CHECK(!(gloss ? WriteGlossMap(dir, key + 1, eac) : WriteReliefMap(dir, key + 1, eac)));
        CHECK(std::filesystem::is_directory(blocked / "occupied"));
        CHECK(!std::filesystem::exists(blocked.string() + ".tmp"));
        std::filesystem::remove_all(blocked);
        CHECK(gloss ? WriteGlossMap(dir, key + 1, eac) : WriteReliefMap(dir, key + 1, eac));
        CHECK(gloss ? HasGlossMap(dir, key + 1) : HasReliefMap(dir, key + 1));
    }
    // Maps of an unknown version (no stamp) go once; this version's stay; a stamp of another version clears them.
    std::filesystem::create_directories(dir / "keep");
    const SweptMaps first = SweepOutdatedMaps(dir);
    CHECK(first.error.empty() && first.files == 2 && first.bytes > 0 && !HasReliefMap(dir, key + 1) &&
          !HasGlossMap(dir, key + 1) && std::filesystem::is_directory(dir / "keep"));
    CHECK(WriteReliefMap(dir, key, eac) && WriteGlossMap(dir, key, eac));
    CHECK(SweepOutdatedMaps(dir).files == 0 && HasReliefMap(dir, key) && HasGlossMap(dir, key));
    std::ofstream(dir / "version", std::ios::trunc) << "1";
    CHECK(SweepOutdatedMaps(dir).files == 2 && !HasReliefMap(dir, key) && SweepOutdatedMaps(dir).files == 0);
    std::filesystem::remove_all(dir);
}

// The relief's material texture (height_map.hpp): the height normalised per region (an atlas of a deep and a shallow
// part: each keeps its own range), its depth the class's, the gloss in G, the mips.
void CheckReliefMaterial()
{
    // Every class with relief has a height (the parallax wherever it can work), the grey height maps their own.
    CHECK(ReliefHasHeight(ReliefClass::Stone) && ReliefHasHeight(ReliefClass::Wood) &&
          ReliefHasHeight(ReliefClass::Plaster) && ReliefHasHeight(ReliefClass::Building) &&
          ReliefHasHeight(ReliefClass::HeightMap) && !ReliefHasHeight(ReliefClass::None) &&
          ReliefHasHeight(ReliefClass::Metal) && ReliefHasHeight(ReliefClass::Prop));
    CHECK(ReliefDepthTexels(ReliefClass::Metal) > 0.0f &&
          ReliefDepthTexels(ReliefClass::Metal) < ReliefDepthTexels(ReliefClass::Prop) &&
          ReliefDepthTexels(ReliefClass::None) == 0.0f);
    // Masonry (stone, buildings) has the deeper world-depth cap of the shader; every other class shares the lower one.
    CHECK(ReliefParallaxMaxDepth(ReliefClass::Stone) == ReliefParallaxMaxDepth(ReliefClass::Building));
    for (const ReliefClass relief : {ReliefClass::HeightMap, ReliefClass::Plaster, ReliefClass::Wood, ReliefClass::Prop,
                                     ReliefClass::Metal, ReliefClass::None})
    {
        CHECK(ReliefParallaxMaxDepth(relief) < ReliefParallaxMaxDepth(ReliefClass::Stone));
        CHECK(ReliefParallaxMaxDepth(relief) == ReliefParallaxMaxDepth(ReliefClass::Wood));
    }
    CHECK(ReliefMethod(ReliefClass::Stone, true) != ReliefMethod(ReliefClass::HeightMap, true));
    const int n = 256;
    NormalMap map;
    map.width = map.height = n;
    map.format = NormalMapFormat::Rg8;
    for (int w = n; w >= 1; w /= 2)
        ++map.mip_count;
    map.rg.assign(NormalMapBytes(n, n), 128);
    // Left half: deep blocks (0..1); right half: shallow planks (0.45..0.55, a seam every 16 texels).
    std::vector<float> height(static_cast<size_t>(n) * n);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            height[static_cast<size_t>(y) * n + x] =
                x < n / 2 ? (((x / 32 + y / 32) & 1) ? 1.0f : 0.0f) : (y % 16 < 2 ? 0.45f : 0.55f);
    std::vector<uint8_t> gloss(static_cast<size_t>(n) * n, 200);
    CHECK(AddReliefMaterial(map, ReliefClass::Stone, height, gloss));
    CHECK(map.material.size() == map.rg.size());
    const auto r = [&](int x, int y) { return map.material[(static_cast<size_t>(y) * n + x) * 2]; };
    // The shallow planks' seams are as deep as the blocks' joints are: the region's own range (not a few percent).
    CHECK(r(3 * n / 4, 64) < 70 && r(3 * n / 4, 72) > 150);
    CHECK(r(16, 16) < 120 && r(48, 16) > 180 && r(48, 16) - r(16, 16) > 90);
    CHECK(map.material[1] == 200);                                               // G: the gloss
    CHECK(Near(map.depth, ReliefDepthTexels(ReliefClass::Stone) * 0.5f, 1e-5f)); // texels of this 256 map
    // A cached map takes its class's current depth at the upload (a texture classified otherwise since keeps its
    // pixels); the preset's mip reduction keeps the depth in UV units.
    NormalMap reclassified = map;
    reclassified.depth = ReliefDepthTexels(ReliefClass::Wood) * static_cast<float>(n) / kReliefMapSize;
    const auto cached_normals = reclassified.rg, cached_material = reclassified.material;
    RefreshReliefDepth(reclassified, ReliefClass::Building);
    CHECK(reclassified.depth == ReliefDepthTexels(ReliefClass::Building) * static_cast<float>(n) / kReliefMapSize);
    CHECK(reclassified.rg == cached_normals && reclassified.material == cached_material);
    // The shader's world-depth clamp leaves the masonry of a 4 m UV span its full depth.
    for (const auto relief : {ReliefClass::Stone, ReliefClass::Building})
        CHECK(ReliefDepthTexels(relief) / 512.0f * 4.0f <= ReliefParallaxMaxDepth(relief));
    const float reclassified_uv_depth = reclassified.depth / reclassified.width;
    DropTopMips(reclassified, n / 2);
    CHECK(reclassified.depth / reclassified.width == reclassified_uv_depth);
    reclassified.material.clear();
    RefreshReliefDepth(reclassified, ReliefClass::Building);
    CHECK(reclassified.depth == 0.0f);

    // DropTopMips keeps the material with its mips and the depth in texels of the new top.
    NormalMap half = map;
    DropTopMips(half, n / 2);
    CHECK(half.width == n / 2 && half.material.size() == half.rg.size() && Near(half.depth, map.depth * 0.5f, 1e-6f));
    CHECK(std::equal(half.material.begin(), half.material.end(),
                     map.material.begin() + static_cast<std::ptrdiff_t>(n) * n * 2));
    // No gloss given: G 0. A flat height, mismatched sizes or a class without height: no material.
    NormalMap plain = map;
    CHECK(AddReliefMaterial(plain, ReliefClass::Wood, height, {}) && plain.material[1] == 0 &&
          Near(plain.depth, ReliefDepthTexels(ReliefClass::Wood) * 0.5f, 1e-5f));
    const std::vector<float> flat(static_cast<size_t>(n) * n, 0.5f);
    CHECK(!AddReliefMaterial(plain, ReliefClass::Stone, flat, {}) && plain.material.empty() && plain.depth == 0.0f);
    CHECK(!AddReliefMaterial(plain, ReliefClass::Stone, std::span(height).first(10), {}));
    CHECK(!AddReliefMaterial(plain, ReliefClass::None, height, {}) && plain.material.empty());
    CHECK(AddReliefMaterial(plain, ReliefClass::HeightMap, height, {}) && !plain.material.empty());
    // A map made without its height (ReliefMethod(..., false)) carries only the gloss: R the top everywhere, G the
    // gloss with its mips, depth 0, which RefreshReliefDepth keeps at the upload (no parallax, no cavity).
    NormalMap glossy = map;
    std::vector<uint8_t> ramp(static_cast<size_t>(n) * n);
    for (size_t t = 0; t < ramp.size(); ++t)
        ramp[t] = static_cast<uint8_t>(t % n < n / 2 ? 40 : 220);
    CHECK(AddGlossMaterial(glossy, ramp) && glossy.material.size() == glossy.rg.size() && glossy.depth == 0.0f &&
          glossy.trust_coverage == 1.0f);
    CHECK(glossy.material[0] == 255 && glossy.material[1] == 40 && glossy.material[(n - 1) * 2 + 1] == 220);
    CHECK(glossy.material[static_cast<size_t>(n) * n * 2] == 255 &&
          glossy.material[static_cast<size_t>(n) * n * 2 + 1] == 40);
    CHECK(glossy.material.back() == 130 && glossy.material[glossy.material.size() - 2] == 255); // the 1x1 mip: the mean
    RefreshReliefDepth(glossy, ReliefClass::Stone);
    CHECK(glossy.depth == 0.0f);
    CHECK(!AddGlossMaterial(glossy, std::span(ramp).first(10)) && glossy.material.empty());
}

void CheckCheapUpgrades()
{
    WeatherInput weather;
    weather.sun_dir = {0.6f, 0.8f, 0.0f};
    weather.fog_density = 0.002f;
    const SkyState noon = ComputeSky(weather, CloudLayers{.ambient_strength = kGeneratedCloudAmbient});

    // Aerial perspective: the game's fog density, a haze layer that thins with the camera's height, world up
    // taken from the view matrix, haze colour = the horizon (gamma encoded).
    const std::array<float, 16> view = {0, 0, 1, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1}; // world y -> view x
    const AerialUniforms low = ComputeAerial(noon, 2.0f, view), high_up = ComputeAerial(noon, 200.0f, view);
    CHECK(low.u_fxAerial[0][3] == 0.002f && Near(low.u_fxAerial[0][1], std::sqrt(noon.horizon[1]), 1e-5f));
    CHECK(low.u_fxAerial[1][0] > 10.0f * high_up.u_fxAerial[1][0] && high_up.u_fxAerial[1][0] > 0.0f);
    CHECK(low.u_fxAerial[2][0] == 1.0f && low.u_fxAerial[2][1] == 0.0f && low.u_fxAerial[1][3] < 1.0f);
    // The emulator's form: a sixth of the haze, relative to the fog density, milder desaturation, no opacity cap.
    const auto fog_low = ComputeAerialFogHaze(2.0f, 0.0f), fog_high = ComputeAerialFogHaze(200.0f, 0.0f);
    CHECK(Near(fog_low[0] * noon.fog_density * 6.0f, low.u_fxAerial[1][0], 1e-7f) && fog_low[0] > 10.0f * fog_high[0]);
    CHECK(fog_low[1] == low.u_fxAerial[1][1] && kAerialFogDesaturation < low.u_fxAerial[1][2]);
    // A fog with its own layer is all layer: fxAerialFog's (1 + h layer) / (1 + h) is the layer's share.
    const auto layered = ComputeAerialFogHaze(2.0f, 40.0f);
    const float share = 0.3f; // (1 - exp(-r)) / r of a ray climbing r layers
    CHECK(Near((1.0f + layered[0] * share) / (1.0f + layered[0]), share, 1e-4f) &&
          Near(layered[1], 1.0f / 40.0f, 1e-7f));
    // A mist adds to it: at the eye's height its whole density, high above nothing of it, and the even part stays.
    CHECK((AddMist(0.002f, fog_low, 0.0f, 14.0f) == std::array{0.002f, fog_low[0], fog_low[1]}));
    const auto misty = AddMist(0.002f, fog_low, 0.005f, 14.0f);
    CHECK(Near(misty[0], 0.007f, 1e-7f) && Near(misty[0] / (1.0f + misty[1]), 0.002f / (1.0f + fog_low[0]), 1e-7f));
    CHECK((misty[2] > fog_low[1] && misty[2] < 1.0f / 14.0f)); // the two layers as one between them
    const auto only_mist = AddMist(0.0f, {0.0f, fog_low[1]}, 0.005f, 14.0f);
    CHECK(Near(only_mist[2], 1.0f / 14.0f, 1e-6f));

    // Scene grades: each mood is distinct, the blend follows the sky continuously.
    const auto sky_at = [](float sun_height) {
        WeatherInput w;
        w.sun_dir = {std::sqrt(1.0f - sun_height * sun_height), sun_height, 0.0f};
        w.daylight = glm::clamp(sun_height * 5.0f + 0.5f, 0.0f, 1.0f); // any even ramp through dusk
        return ComputeSky(w, CloudLayers{.ambient_strength = kGeneratedCloudAmbient});
    };
    const glm::vec3 grey{0.5f, 0.5f, 0.5f};
    const glm::vec3 gain_identity{1.0f, 1.0f, 1.0f};
    const ColorGrade day = SceneGrade(sky_at(0.8f), 0.0f, 0.0f), dusk = SceneGrade(sky_at(0.08f), 0.0f, 0.0f);
    const ColorGrade night = SceneGrade(sky_at(-0.5f), 0.0f, 0.0f), storm = SceneGrade(sky_at(0.8f), 1.0f, 0.0f);
    const ColorGrade indoors = SceneGrade(sky_at(-0.5f), 0.0f, 1.0f);
    CHECK(day == ColorGrade::ForMood(ColorGrade::Mood::TropicalNoon) &&
          night == ColorGrade::ForMood(ColorGrade::Mood::Night));
    CHECK(indoors == ColorGrade::ForMood(ColorGrade::Mood::Interior));
    CHECK(dusk.Apply(grey)[0] > dusk.Apply(grey)[2] + 0.015f);   // warm
    CHECK(night.Apply(grey)[2] > night.Apply(grey)[0] + 0.015f); // cool
    CHECK(storm.Apply(grey)[2] > storm.Apply(grey)[0]);          // cool
    // Restrained: the moods shift hue and warmth only, never contrast, saturation or exposure.
    for (const ColorGrade *mood : {&day, &dusk, &night, &storm, &indoors})
        CHECK(mood->contrast == 1.0f && mood->saturation == 1.0f && mood->vibrance == 0.0f && mood->exposure == 0.0f &&
              mood->gain == gain_identity);
    // A game's ACES camera: black stays black, grey rises monotonically to near white; its log contrast pivots on mid
    // grey (0.18 keeps its output, darker rises, brighter falls); its saturation spreads a colour from its grey.
    const AcesCamera neutral;
    CHECK(AcesCameraTransform(glm::vec3(0.0f), neutral) == glm::vec3(0.0f));
    float last = 0.0f;
    for (float v = 0.01f; v < 64.0f; v *= 2.0f)
    {
        const float out = AcesCameraTransform(glm::vec3(v), neutral).g;
        CHECK(out > last);
        last = out;
    }
    CHECK(last > 0.95f);
    AcesCamera flat;
    flat.contrast = 0.7f;
    CHECK(Near(AcesCameraTransform(glm::vec3(0.18f), flat).g, AcesCameraTransform(glm::vec3(0.18f), neutral).g, 1e-3f));
    CHECK(AcesCameraTransform(glm::vec3(0.02f), flat).g > AcesCameraTransform(glm::vec3(0.02f), neutral).g);
    CHECK(AcesCameraTransform(glm::vec3(2.0f), flat).g < AcesCameraTransform(glm::vec3(2.0f), neutral).g);
    AcesCamera vivid;
    vivid.saturation = 1.2f;
    const glm::vec3 teal{0.05f, 0.2f, 0.25f};
    const glm::vec3 a = AcesCameraTransform(teal, neutral), b = AcesCameraTransform(teal, vivid);
    CHECK(b.b - b.r > a.b - a.r);
    // A camera that grades and tones the luminance: grey rises the same way; its contrast pivots on mid grey too but
    // moves no light by more than contrast - 1 stops, so a deep shadow stays far lighter than in ACEScc; a colour keeps
    // the luminance of the grey as bright as it, its saturation about that luminance; nothing leaves the display.
    {
        const glm::vec3 luma{0.2126f, 0.7152f, 0.0722f};
        AcesCamera toned;
        toned.by_luminance = true;
        CHECK(AcesCameraTransform(glm::vec3(0.0f), toned) == glm::vec3(0.0f));
        // The curve at mid grey: 0.18 (0.92 x 0.18 + 0.113) / (0.18 (0.18 + 0.68) + 0.182).
        CHECK(Near(AcesCameraTransform(glm::vec3(0.18f), toned).g, 0.14891f, 1e-3f));
        AcesCamera hard = toned, hard_channels;
        hard.contrast = hard_channels.contrast = 1.25f;
        CHECK(
            Near(AcesCameraTransform(glm::vec3(0.18f), hard).g, AcesCameraTransform(glm::vec3(0.18f), toned).g, 1e-3f));
        const float shadow = AcesCameraTransform(glm::vec3(0.002f), hard).g;
        CHECK(shadow > AcesCameraTransform(glm::vec3(0.002f * std::exp2(-0.25f)), toned).g);
        CHECK(shadow > 2.0f * AcesCameraTransform(glm::vec3(0.002f), hard_channels).g);
        const float dim = glm::dot(teal, luma);
        const glm::vec3 kept = AcesCameraTransform(teal, toned);
        CHECK(Near(glm::dot(kept, luma), AcesCameraTransform(glm::vec3(dim), toned).g, 4e-3f));
        AcesCamera rich = toned;
        rich.saturation = 1.2f;
        const glm::vec3 richer = AcesCameraTransform(teal, rich);
        CHECK(richer.b - richer.r > kept.b - kept.r);
        CHECK(Near(glm::dot(richer, luma), glm::dot(kept, luma), 1e-3f));
        const glm::vec3 fire = AcesCameraTransform({40.0f, 2.0f, 0.0f}, rich);
        CHECK(fire.r <= 1.0f && fire.b >= 0.0f && fire.r > fire.g && fire.g > fire.b);
    }
    // Its table maps the log of the light: the texel of 0.18 holds the sRGB of the camera's output there.
    SceneLook look;
    look.aces = neutral;
    const std::vector<uint8_t> table = BuildLutRgba8(ColorGrade{}, 33, look);
    const float coord = (std::log2(0.18f) - kAcesLutLog2Min) / (kAcesLutLog2Max - kAcesLutLog2Min);
    CHECK(Near(AcesLutLight(glm::vec3(coord)).g, 0.18f, 1e-4f));
    const float shown = SampleLut(table, 33, glm::vec3(coord)).g;
    const float linear = AcesCameraTransform(glm::vec3(0.18f), neutral).g;
    CHECK(Near(shown, 1.055f * std::pow(linear, 1.0f / 2.4f) - 0.055f, 2.0f / 255.0f));
    // A small step of the sun is a small step of the grade (no jump at dusk).
    float worst = 0.0f;
    for (int i = 0; i < 60; ++i)
    {
        const auto a = SceneGrade(sky_at(-0.3f + 0.01f * i), 0.0f, 0.0f).Apply(grey),
                   b = SceneGrade(sky_at(-0.29f + 0.01f * i), 0.0f, 0.0f).Apply(grey);
        worst = std::max({worst, std::fabs(a[0] - b[0]), std::fabs(a[2] - b[2])});
    }
    CHECK(worst < 0.02f);
    // The post chain rebuilds the table only when the drift shows in 8-bit output.
    CHECK(LookDifference({day}, {day}) == 0.0f && LookDifference({day}, {night}) > 0.01f);
    const ColorGrade user = ColorGrade::Preset(GradePreset::Caribbean);
    // Built two slices at a time (the post chain's background rebuild), the table is the same.
    std::vector<uint8_t> sliced(8 * 8 * 8 * 4);
    for (int first = 0; first < 8; first += 2)
        BuildLutSlices(user, 8, {dusk}, first, 2, sliced.data());
    CHECK(sliced == BuildLutRgba8(user, 8, {dusk}));
    CHECK(LookDifference({SceneGrade(sky_at(0.5f), 0.0f, 0.0f)}, {SceneGrade(sky_at(0.501f), 0.0f, 0.0f)}) <
          0.5f / 255.0f);
    // The scene grade is applied before the player's grade.
    const std::vector<uint8_t> both = BuildLutRgba8(user, 8, {night});
    const auto expected = user.Apply(night.Apply({1.0f / 7.0f, 3.0f / 7.0f, 5.0f / 7.0f}));
    const uint8_t *texel = &both[((5 * 8 + 3) * 8 + 1) * 4];
    CHECK(std::abs(texel[0] - static_cast<int>(std::lround(expected[0] * 255.0f))) <= 1 &&
          std::abs(texel[2] - static_cast<int>(std::lround(expected[2] * 255.0f))) <= 1);
}

int g_log_lines = 0;
int g_debug_lines = 0;

void CheckReliefRules()
{
    CHECK(NormalizeTexturePath("Locations\\Bump_City.tga.tx") == "locations/bump_city");
    CHECK(NormalizeTexturePath("resource\\textures\\Ships\\Brig1\\Hull1\\bortoutbrig.TGA") ==
          "ships/brig1/hull1/bortoutbrig");
    // The world map names its textures with a leading separator (otherwise its sea frames asked for relief).
    CHECK(NormalizeTexturePath("\\WorldMap\\sea\\ani\\wave_0000") == "worldmap/sea/ani/wave_0000");
    CHECK(NormalizeTexturePath("/worldmap/clouds") == "worldmap/clouds");
    CHECK(ClassifyTextureName(NormalizeTexturePath("/worldmap/sea/ani/wave_0017")).relief == ReliefClass::None);
    CHECK(NameSuggestsHeightMap("bump_houses") && NameSuggestsHeightMap("ships/sailbumpu1") &&
          NameSuggestsHeightMap("sph2_bump2"));
    CHECK(!NameSuggestsHeightMap("bumpy_folder/wall") && !NameSuggestsHeightMap("deckplanksu2"));

    // Grey with the channel error of DXT compression is grey; a tinted texture is not.
    std::vector<uint8_t> grey, tinted;
    for (int i = 0; i < 1024; ++i)
    {
        const uint8_t v = static_cast<uint8_t>(i % 251);
        grey.insert(grey.end(), {v, static_cast<uint8_t>(std::min(v + (i % 5), 255)),
                                 static_cast<uint8_t>(std::max(v - (i % 7), 0)), 255});
        tinted.insert(tinted.end(), {v, static_cast<uint8_t>(v / 2), static_cast<uint8_t>(v / 3), 255});
    }
    CHECK(IsGrayscale(grey) && !IsGrayscale(tinted) && !IsGrayscale({}));

    // The table on names from TEHO's RESOURCE/Textures.
    const auto relief = [](const char *path) { return ClassifyTextureName(NormalizeTexturePath(path)).relief; };
    const ReliefClass N = ReliefClass::None, S = ReliefClass::Stone, W = ReliefClass::Wood, B = ReliefClass::Building,
                      P = ReliefClass::Plaster;
    const std::pair<const char *, ReliefClass> cases[] = {
        // stone and brick
        {"StoneH2_walls.tga.tx", S},
        {"BigBarBrick.tga", S},
        {"rockK1a", S},
        {"skala_jungle", S},
        {"cobbleM1", S},
        {"TOWN_COB", S},
        {"Beton_2", S},
        {"fort_fra_0", S},
        {"TortugaFortMain", S},
        {"cavernTileU4", S},
        {"tileU8", S},
        {"063pierres", S},
        {"pierStone1", S},
        {"lighthouseU1", S},
        {"incas_hram", S},
        {"Crypt_0", S},
        // wood, planks, ships
        {"woodPlanksU1", W},
        {"deckPlanksT5", W},
        {"Capdeck_2", W},
        {"dm_barque", W},
        {"Gundeck_1", W},
        {"pierWood1", W},
        {"balkU3", W},
        {"doorU1", W},
        {"Hold_1", W},
        {"TOWN_WOOD", W},
        {"Ships\\Brig1\\Hull1\\bortoutbrig", W},
        {"Ships\\Barque1\\Hull3\\deckPlanksT3", W},
        {"Ships\\deck", W},
        {"cabinet1c", W},
        // building atlases
        {"BigHouse01", B},
        {"Residence2_walls", B},
        {"Tavern1_walls", B},
        {"tavern1ins", B},
        {"church2_walls", B},
        {"Foudation_Win_Door.tga.tx", B},
        {"Foudation_Win2Door.tga.tx", B},
        {"hut1", B},
        {"hut2", B},
        {"hut3", B},
        {"hut4", B},
        {"barn2", B},
        {"Hut1_walls", B},
        {"Hut2_walls", B},
        {"Hut3_walls", B},
        {"Hut4_walls", B},
        {"barn2_wall", B},
        {"windmill_walls", B},
        {"FlH03", B},
        {"SpH4_walls", B},
        {"Shipyard1", B},
        {"objects_tex2", W},
        // Mixed residence interiors and compound floor names stay shallow (no POM).
        {"residence1ins.tga.tx", P},
        {"residence4ins.tga.tx", P},
        {"residence2_tex.tga.tx", P},
        {"residence3_tex.tga.tx", P},
        {"Residence_5_inside.tga.tx", P},
        {"SmallResidence.tga.tx", P},
        {"Pirate_residence.tga.tx", P},
        {"TwoFloorHouse.tga.tx", P},
        {"estateFloorU1.tga.tx", P},
        {"parquetU1.tga.tx", P},
        {"floortile.tga.tx", P},
        {"stone_floor", P},
        {"residence_carpet", P},
        {"house_cloth", P},
        {"stone_fabric", P},
        {"residence6_inside", P},
        {"residence7ins", P},
        {"residence8_tex", P},
        {"residence_ins_wall", B},
        {"fort_inside_wall", S},
        {"stone_wall", S},
        {"painting_floor", N},
        {"leaf_residence_inside", N},
        {"loading/residence6_inside", N},
        {"Residence1.tga.tx", B},
        {"Residence2.tga.tx", B},
        {"Residence3.tga.tx", B},
        {"Residence4.tga.tx", B},
        {"Residence4a.tga.tx", B},
        // plaster, ground
        {"Celling", P},
        {"floorU3", P},
        {"groundK2", P},
        {"1sand1", P},
        {"shoreU5", P},
        {"dirtK3", P},
        {"tropa256", P},
        {"jungleU5", P},
        {"1grass1", P},
        {"grassgreen1", P},
        // no relief: characters, UI, sky, water, glass, foliage cards, cloth and sails, decals, light, lightmaps
        {"Characters\\Lo_Man_1", ReliefClass::Character},
        {"INTERFACES\\PORTRAITS\\128\\face_1", N},
        {"BATTLE_INTERFACE\\cannons", N},
        {"WEATHER\\SKIES\\day", N},
        {"lighting\\day1\\Fort_lm", N},
        {"Ships\\parus_common", N},
        {"Ships\\Mayfang1\\Hull1\\mayfang1_alpha", N},
        {"Ships\\trailShip", N},
        {"sky_up", N},
        {"water1", N},
        {"sea_1", N},
        {"GlassWindow", N},
        {"windBigHouse01", N},
        {"res_win", N},
        {"occlTempleU1", N},
        {"reflChurchU2", N},
        {"MontserratMask", N},
        {"PalmsSprites", N},
        {"leafPalms", N},
        {"Ferns", N},
        {"tree4", N},
        {"cloth1", P},
        {"carpetU4", P},
        {"ropeU1", N},
        {"FishingNets", N},
        {"SignboardsA", N},
        {"smoke_dirt", N},
        {"bonfire_small", N},
        {"corona01", N},
        {"fonar", ReliefClass::Metal},
        {"lighthouseFonarU1", ReliefClass::Metal},
        {"candle4c", N},
        {"WaterFall", N},
        {"River1", N},
        {"metalU4", ReliefClass::Metal},
        {"cannon_T1", ReliefClass::Metal},
        {"skelet3", ReliefClass::Prop},
        {"telo", N},
        {"Item_Rapier02", ReliefClass::Metal},
        {"ammo/katana", ReliefClass::Metal},
        {"items/purse", ReliefClass::Prop},
        {"islands/caiman/caiman", ReliefClass::Prop},
        {"islands/nevis/nevismask", N},
        {"grass/grass_1", N},
        {"Ships/Brig1/Hull1/cannon_brig", ReliefClass::Metal},
        {"MenuWoodFlooooor01", N},
        {"interfaces/Foudation_Win_Door", N},
        {"loading/Hut2_walls", N},
        {"windhutinside", N},
        {"hutinside", W},
        {"barn1", W},
        {"hut2_bump", W},
        {"hut2_walls_bump", W},
        {"HiDeckalpha", N},
        {"cap_deck_glass", N},
        {"Particles_list", N},
        {"shadow2", N},
        {"back_jungle", N},
    };
    for (const auto &[path, expected] : cases)
        if (relief(path) != expected)
        {
            std::printf("FAILED relief rule: %s is %s, expected %s\n", path, ReliefClassName(relief(path)),
                        ReliefClassName(expected));
            ++failures;
        }
    // An unknown name is a prop (the last rule, which says so).
    CHECK(ClassifyTextureName("antigua").rule != nullptr && ClassifyTextureName("antigua").relief == ReliefClass::Prop);

    storm::render::SetLogSinks(
        "check", {std::make_shared<spdlog::sinks::callback_sink_mt>([](const spdlog::details::log_msg &msg) {
            ++(msg.level == spdlog::level::debug ? g_debug_lines : g_log_lines);
        })});
    ReliefClassifier classifier;
    const auto verdict = [&](const char *path, const std::vector<uint8_t> &pixels) {
        return classifier.Classify(path, pixels);
    };
    CHECK(verdict("bump_city.tga.tx", grey).relief == ReliefClass::HeightMap);
    // A coloured "bump" texture is an ordinary one: here the table's stone.
    CHECK(verdict("bump_rock.tga", tinted).relief == S);
    // The sea's animated bump frames stay without relief (folder rule), grey or not.
    CHECK(verdict("WEATHER\\SEA\\BUMP_G2MX\\seabump0017.tga.tx", grey).relief == N);
    CHECK(verdict("deckPlanksU2.tga", {}).relief == W);
    CHECK(verdict("Antigua.tga.tx", {}).relief == ReliefClass::Prop);
    CHECK(verdict("deckPlanksU2.tga", {}).relief == W); // a repeat: decided again, not logged again
    // One debug line per texture, nothing at the normal levels.
    CHECK(g_debug_lines == 5 && g_log_lines == 0);
    storm::render::SetLogSinks({}, {});
}
} // namespace

// Every preset on every GPU-family profile: constrained settings are valid, every loss is reported, and the
// low preset never needs anything.
void CheckCapsProfiles()
{
    Support all;
    all.lut_3d = all.shadow_map = all.scene_depth = all.normal_map = true;
    all.lamp_depth = LampDepth::D24;
    all.msaa_samples = 4;
    all.msaa_depth = all.anisotropy = all.smaa = all.temporal = true;
    for (int p = 0; p < static_cast<int>(CapsProfile::Count); ++p)
    {
        const auto profile = static_cast<CapsProfile>(p);
        const Support support = RestrictSupport(all, profile);
        CHECK(std::string(CapsProfileName(profile)) != "?");
        for (QualityPreset preset : {QualityPreset::Low, QualityPreset::Medium, QualityPreset::High})
        {
            const Settings requested = Settings::FromPreset(preset);
            std::vector<std::string> changes;
            const Settings constrained = ConstrainSettings(requested, support, changes);
            CHECK(ValidateSettings(constrained, support).empty());
            CHECK(changes.empty() == (constrained == requested));
            if (preset == QualityPreset::Low)
                CHECK(changes.empty());
            if (support.msaa_samples < 2)
                CHECK(constrained.msaa == 1 && !constrained.alpha_to_coverage);
            // Every phone without MSAA still gets anti-aliasing on Средняя / Высокая: SMAA in its place.
            if (preset != QualityPreset::Low)
                CHECK(constrained.smaa == (support.msaa_samples < 2));
        }
    }
    // A profile only removes.
    CHECK(RestrictSupport(Support{}, CapsProfile::MaliG5x).msaa_samples == 1);
}

// Axis-aligned box as 12 triangles (the AO bake only needs surfaces).
void AddBox(std::vector<glm::vec3> &p, std::vector<uint32_t> &i, glm::vec3 lo, glm::vec3 hi)
{
    const uint32_t base = static_cast<uint32_t>(p.size());
    for (int c = 0; c < 8; ++c)
        p.push_back({c & 1 ? hi[0] : lo[0], c & 2 ? hi[1] : lo[1], c & 4 ? hi[2] : lo[2]});
    const uint32_t faces[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
    for (const auto &f : faces)
        for (const uint32_t t : {f[0], f[1], f[2], f[0], f[2], f[3]})
            i.push_back(base + t);
}

// A hall over a cellar: the cellar's lamps are in no cell of the hall, but where the stairs' hole lets their light up.
void CheckLampSight()
{
    std::vector<glm::vec3> p;
    std::vector<uint32_t> idx;
    AddBox(p, idx, {0.0f, -3.0f, 0.0f}, {12.0f, -2.9f, 6.0f}); // the cellar's floor
    AddBox(p, idx, {0.0f, -0.2f, 0.0f}, {9.0f, 0.0f, 6.0f});   // the hall's floor: none past x 9, the stairs
    const Occluders still(p, idx);
    const Lamp cellar{{2.5f, -0.6f, 3.0f}, {1.0f, 1.0f, 1.0f}, 6.0f},
        stairs{{8.5f, -0.6f, 3.0f}, {1.0f, 1.0f, 1.0f}, 6.0f};
    LampSight down = SeeFromLamp(still, cellar.position, cellar.range, {}),
              by_stairs = SeeFromLamp(still, stairs.position, stairs.range, {});
    const glm::vec3 table_lo{2.0f, 0.5f, 3.0f}, table_hi{3.0f, 1.5f, 4.0f};
    CHECK(!LightGetsTo(down, table_lo, table_hi));
    CHECK(LightGetsTo(down, {2.0f, -3.0f, 4.0f}, {3.0f, -2.0f, 5.0f})); // the cellar's floor
    CHECK(LightGetsTo(by_stairs, {10.0f, 0.5f, 3.0f}, {11.0f, 1.5f, 4.0f}));
    CHECK(!LightGetsTo(by_stairs, {5.0f, 0.5f, 3.0f}, {6.0f, 1.5f, 4.0f}));
    // Its own fixture does not stop it.
    std::vector<uint32_t> floor;
    for (uint32_t t = 12; t < 24; ++t)
        floor.push_back(t);
    CHECK(LightGetsTo(SeeFromLamp(still, cellar.position, cellar.range, floor), table_lo, table_hi));
    for (const glm::vec3 &lit : down.lit)
        CHECK(lit.y < -0.2f && lit.y > -2.95f);
    // The grid: the same two lamps, with and without what they see.
    const Lamp lamps[] = {cellar, stairs};
    const float reach[] = {6.0f, 6.0f};
    const LampSight *const sight[] = {&down, &by_stairs};
    const auto held = [&](const LampGrid &grid, int x, int y, int z) {
        const uint8_t *cell = &grid.rgba[((static_cast<size_t>(z) * grid.ny + y) * 2 * grid.nx + x) * 4];
        return std::count_if(cell, cell + 4, [](uint8_t id) { return id != 0; });
    };
    const glm::vec3 lo{0.0f, -3.0f, 0.0f}, hi{12.0f, 2.0f, 6.0f};
    const LampGrid blind = BuildLampGrid(lamps, reach, lo, hi, 1.0f, 64, 16),
                   grid = BuildLampGrid(lamps, reach, lo, hi, 1.0f, 64, 16, sight);
    // No lamp leaves a cell it is in the shadow of: what is baked there gives its part of that lamp back.
    CHECK(held(blind, 3, 4, 3) == 2 && held(grid, 3, 4, 3) == 2 && held(grid, 3, 0, 3) == 2);
    // But where only the stairs' lamp shines it is the first, also where the cellar's is the stronger by distance.
    int passed = 0;
    for (int z = 0; z < 6; ++z)
        for (int y = 0; y < 5; ++y)
            for (int x = 0; x < 12; ++x)
            {
                const glm::vec3 a = lo + glm::vec3(x, y, z);
                const size_t at = ((static_cast<size_t>(z) * grid.ny + y) * 2 * grid.nx + x) * 4;
                if (held(blind, x, y, z) != 2 || LightGetsTo(down, a, a + 1.0f) || !LightGetsTo(by_stairs, a, a + 1.0f))
                    continue;
                CHECK(grid.rgba[at] == 2);
                passed += blind.rgba[at] == 1;
            }
    CHECK(passed > 0);
    // The cell right over the cellar's lamp: it lights the floor's underside there, and comes after the stairs' lamp
    // once the camera sees nothing of it.
    const auto first = [&] {
        return BuildLampGrid(lamps, reach, lo, hi, 1.0f, 64, 16, sight).rgba[((3 * 5 + 2) * 2 * 12 + 2) * 4];
    };
    CHECK(first() == 1);
    down.seen = 0;
    CHECK(first() == 2);
}

void CheckFixtures()
{
    // A tavern table with a candlestick, a street lantern on its post by a house wall, a sconce's arm on that wall; the
    // ground under all of them.
    std::vector<glm::vec3> p;
    std::vector<uint32_t> idx;
    AddBox(p, idx, {-20.0f, -0.1f, -20.0f}, {20.0f, 0.0f, 20.0f}); // 0: the ground
    AddBox(p, idx, {0.0f, 0.75f, 0.0f}, {1.2f, 0.8f, 0.8f});       // 1: the table top
    AddBox(p, idx, {0.55f, 0.8f, 0.35f}, {0.65f, 1.0f, 0.45f});    // 2: the candlestick on it
    AddBox(p, idx, {4.9f, 0.0f, 4.9f}, {5.1f, 2.3f, 5.1f});        // 3: the lantern's post
    AddBox(p, idx, {4.8f, 2.3f, 4.8f}, {5.2f, 2.8f, 5.2f});        // 4: the lantern on it
    AddBox(p, idx, {6.0f, 0.0f, 0.0f}, {6.3f, 4.0f, 10.0f});       // 5: a house wall
    AddBox(p, idx, {5.7f, 2.0f, 2.95f}, {6.0f, 2.1f, 3.05f});      // 6: a sconce's arm on it
    AddBox(p, idx, {8.0f, 0.0f, 7.9f}, {8.15f, 3.0f, 8.05f});      // 7: a gallows post
    AddBox(p, idx, {8.15f, 2.9f, 7.95f}, {8.9f, 3.0f, 8.05f});     // 8: its arm; the lantern under it has no collision
    // The same mesh as the game stores it: every triangle with vertices of its own (normals, texture coordinates).
    std::vector<glm::vec3> loose;
    std::vector<uint32_t> loose_idx;
    for (const uint32_t v : idx)
    {
        loose_idx.push_back(static_cast<uint32_t>(loose.size()));
        loose.push_back(p[v]);
    }
    const std::vector<std::vector<glm::vec3>> flames = {{{0.6f, 1.15f, 0.4f}},
                                                        {{5.0f, 2.55f, 5.0f}},
                                                        {{5.75f, 2.25f, 3.0f}},
                                                        {{-10.0f, 3.0f, -10.0f}},
                                                        {{8.7f, 2.5f, 8.0f}}};
    for (const bool welded : {true, false})
    {
        const std::vector<Fixture> f = welded ? FindFixtures(p, idx, flames) : FindFixtures(loose, loose_idx, flames);
        const auto box_of = [](uint32_t triangle) { return triangle / 12; };
        CHECK(f.size() == 5);
        // The candlestick, not the table under it or the ground.
        CHECK(f[0].pieces == 1 && f[0].triangles.size() == 12 && box_of(f[0].triangles.front()) == 2);
        // The lantern and its post, not the ground or the wall.
        CHECK(f[1].pieces == 2 && f[1].triangles.size() == 24 && box_of(f[1].triangles.front()) == 3 &&
              box_of(f[1].triangles.back()) == 4);
        // The sconce's arm, not the wall.
        CHECK(f[2].pieces == 1 && box_of(f[2].triangles.front()) == 6);
        // A flame with nothing around it: no fixture (the caller falls back to the sphere around the flame).
        CHECK(f[3].pieces == 0 && f[3].triangles.empty());
        CHECK(std::is_sorted(f[1].triangles.begin(), f[1].triangles.end()));
        // The gallows: the arm the lantern hangs from and its post.
        CHECK(f[4].pieces >= 1 && f[4].triangles.size() == 24 && box_of(f[4].triangles.front()) == 7 &&
              box_of(f[4].triangles.back()) == 8);
        constexpr float kNothing = std::numeric_limits<float>::max();
        // How far each flame is from what is no fixture: the table top, nothing near, the wall, nothing, nothing.
        CHECK(Near(f[0].clear, 0.35f, 1e-4f) && f[1].clear == kNothing && Near(f[2].clear, 0.25f, 1e-4f) &&
              f[3].clear == kNothing && f[4].clear == kNothing);
    }
    // A table without a candlestick: a flame low over it, one past its edge, a fixture of two flames, a lamp without
    // one.
    {
        constexpr float kNothing = std::numeric_limits<float>::max();
        std::vector<glm::vec3> table;
        std::vector<uint32_t> table_idx;
        AddBox(table, table_idx, {0.0f, 0.75f, 0.0f}, {2.4f, 0.8f, 0.8f});
        const std::vector<Fixture> on =
            FindFixtures(table, table_idx,
                         std::vector<std::vector<glm::vec3>>{
                             {{1.0f, 0.9f, 0.4f}}, {{2.7f, 1.1f, 0.4f}}, {{1.0f, 1.2f, 0.4f}, {1.2f, 1.0f, 0.4f}}, {}});
        CHECK(Near(on[0].clear, 0.1f, 1e-4f) && Near(on[1].clear, std::hypot(0.3f, 0.3f), 1e-4f) &&
              Near(on[2].clear, 0.2f, 1e-4f) && on[3].clear == kNothing);
        CHECK(on[0].pieces == 0 && on[2].pieces == 0);
        // A brazier: the fire over its middle is its own, a candle at its rim stands on it.
        std::vector<glm::vec3> bowl;
        std::vector<uint32_t> bowl_idx;
        AddBox(bowl, bowl_idx, {0.0f, 0.6f, 0.0f}, {0.7f, 0.8f, 0.7f});
        const std::vector<Fixture> fire = FindFixtures(
            bowl, bowl_idx, std::vector<std::vector<glm::vec3>>{{{0.35f, 0.87f, 0.35f}}, {{0.1f, 0.87f, 0.35f}}});
        CHECK(fire[0].clear == kNothing && Near(fire[1].clear, 0.07f, 1e-4f));
    }
    // Left out of the lamp's casters: TrianglesInSphere skips them.
    const TriangleGrid grid = BuildTriangleGrid(p, idx, 4.0f);
    std::vector<uint32_t> near, seen;
    const std::vector<Fixture> f = FindFixtures(p, idx, flames);
    TrianglesInSphere(grid, idx, {5.0f, 2.55f, 5.0f}, 3.0f, near, seen, f[1].triangles);
    // (vertex v belongs to box v / 8)
    const auto boxes = [](const std::vector<uint32_t> &list) {
        std::set<uint32_t> in;
        for (const uint32_t v : list)
            in.insert(v / 8);
        return in;
    };
    CHECK(boxes(near) == std::set<uint32_t>({0, 5, 6})); // the ground, the wall, the sconce's arm
    std::vector<uint32_t> all;
    TrianglesInSphere(grid, idx, {5.0f, 2.55f, 5.0f}, 3.0f, all, seen);
    CHECK(boxes(all) == std::set<uint32_t>({0, 3, 4, 5, 6})); // without the skip: the lantern and its post too
}

// A game's interior light: the box turned as that engine turns it, the fade from its faces, and the probes of the
// hour weighted by their validity, so the filtered sum over the alpha is the mean over the valid probes.
void CheckInteriorLight()
{
    using namespace storm::fx;
    const auto axes = InteriorBoxAxes({0.0f, 90.0f, 0.0f});
    CHECK(Near(axes[0].z, -1.0f, 1e-6f) && Near(axes[2].x, 1.0f, 1e-6f) && Near(axes[1].y, 1.0f, 1e-6f));
    InteriorLight light;
    InteriorLight::Volume &volume = light.volumes.emplace_back();
    volume.box.size = {4.0f, 2.0f, 2.0f};
    volume.blend_distance = 0.5f;
    CHECK(InteriorCoverage(volume, {0.0f, 0.0f, 0.0f}) == 1.0f);
    CHECK(InteriorCoverage(volume, {1.75f, 0.0f, 0.0f}) == 0.5f);
    CHECK(InteriorCoverage(volume, {2.1f, 0.0f, 0.0f}) == 0.0f);
    // The camera's exposure in two overlapping volumes: their EVs mixed by their fades, times the strongest fade.
    const std::array<float, 4> noon{0.0f, 1.0f, 0.0f, 0.0f};
    volume.periods[1].exposure_ev = 1.0f;
    InteriorLight::Volume second = volume;
    second.box.center = {1.0f, 0.0f, 0.0f};
    second.periods[1].exposure_ev = 0.0f;
    light.volumes.push_back(second);
    CHECK(Near(InteriorExposureEv(light, noon, {0.0f, 0.0f, 0.0f}), 0.5f, 1e-6f));         // both full: the mean
    CHECK(Near(InteriorExposureEv(light, noon, {1.75f, 0.0f, 0.0f}), 1.0f / 3.0f, 1e-6f)); // fades 0.5 and 1: 0.5 / 1.5
    CHECK(InteriorExposureEv(light, noon, {3.5f, 0.0f, 0.0f}) == 0.0f);
    // The settings of the hour: the periods' mixed by their shares, the day's under static lighting.
    second.periods[3].exposure_ev = 2.0f;
    CHECK(Near(InteriorSettings(second, {0.0f, 0.25f, 0.0f, 0.75f}).exposure_ev, 1.5f, 1e-6f));
    second.static_lighting = true;
    CHECK(InteriorSettings(second, {0.0f, 0.0f, 0.0f, 1.0f}).exposure_ev == 0.0f);
    InteriorLight::Volume room;
    InteriorLight::Grid &grid = room.grid;
    grid.dims = {2, 1, 1};
    for (InteriorLight::Settings &settings : room.periods)
    {
        settings.strength = 2.0f;
        settings.directionality = 0.5f;
    }
    InteriorLight::Probe lit{{0.1f, 0.2f, 0.3f}, {glm::vec3(0.0f), glm::vec3(0.4f), glm::vec3(0.0f)}, true};
    InteriorLight::Probe wall{{9.0f, 9.0f, 9.0f}, {}, false};
    InteriorLight::Probe night = lit;
    for (size_t k = 0; k < 16; ++k)
        night.depth[k] = 10.0f + float(k);
    grid.periods[1] = {lit, wall};
    grid.periods[3] = {night, night};
    CHECK(BuildInteriorLight(room, {1.0f, 0.0f, 0.0f, 0.0f}).empty()); // dawn is not baked
    const size_t texels = 2 * kInteriorSlabs * 4;
    const std::vector<float> mix = BuildInteriorLight(room, {0.0f, 0.4f, 0.0f, 0.6f});
    CHECK(mix.size() == texels);
    if (mix.size() != texels)
        return;
    // Probe 0, valid in both periods: dc times strength, valid 1; its first band along y times directionality.
    CHECK(Near(mix[0], 0.2f, 1e-6f) && Near(mix[3], 1.0f, 1e-6f));
    CHECK(Near(mix[(2 * 2 + 0) * 4 + 1], 0.4f, 1e-6f));
    // Probe 1, inside a wall by day: the night's light alone, and its validity the night's share.
    CHECK(Near(mix[4], 0.2f, 1e-6f) && Near(mix[7], 0.6f, 1e-6f));
    // The depths of the larger share's period, a row of four bins a slab: probe 0's bins 0..3 and 12..15.
    CHECK((mix[(4 * 2 + 0) * 4] == 10.0f && mix[(4 * 2 + 0) * 4 + 3] == 13.0f));
    CHECK((mix[(7 * 2 + 0) * 4] == 22.0f && mix[(7 * 2 + 0) * 4 + 3] == 25.0f));
    CHECK(BuildInteriorLight(room, {0.0f, 0.6f, 0.0f, 0.4f})[(4 * 2 + 0) * 4] == 0.0f); // the day's
    // The windows' sight: a slab for every four after the eight, what is hidden times the validity.
    grid.windows = 5;
    grid.sight = {255, 0, 51, 255, 0, 255, 255, 255, 255, 0};
    const std::vector<float> seen = BuildInteriorLight(room, {0.0f, 0.4f, 0.0f, 0.6f});
    CHECK(seen.size() == 2 * 10 * 4);
    if (seen.size() != 2 * 10 * 4)
        return;
    CHECK(seen[(8 * 2 + 0) * 4 + 0] == 0.0f && Near(seen[(8 * 2 + 0) * 4 + 1], 1.0f, 1e-6f) &&
          Near(seen[(8 * 2 + 0) * 4 + 2], 0.8f, 1e-6f));
    CHECK(Near(seen[(9 * 2 + 0) * 4], 1.0f, 1e-6f) && Near(seen[(9 * 2 + 1) * 4], 0.6f, 1e-6f));
    // Static lighting: the day's light at night, the day's validity.
    room.static_lighting = true;
    CHECK(Near(BuildInteriorLight(room, {0.0f, 0.0f, 0.0f, 1.0f})[7], 0.0f, 1e-6f));
    room.static_lighting = false;
    // Two volumes' probes in one texture, one above the other, each at its own corner of the layers.
    InteriorLight two;
    two.volumes = {room, room};
    two.volumes[1].grid = {};
    two.volumes[1].grid.dims = {1, 2, 1};
    two.volumes[1].grid.periods[1] = {wall, lit};
    const InteriorTexels stack = BuildInteriorTexels(two, noon);
    CHECK((stack.size == std::array<int, 3>{2, 2, 18} && stack.first == std::vector<int>{0, 10}));
    if (stack.rgba.size() != 2 * 2 * 18 * 4)
        return;
    CHECK(Near(stack.rgba[0], 0.2f, 1e-6f));                // the first's probe 0
    CHECK(Near(stack.rgba[(10 * 4 + 2) * 4], 0.2f, 1e-6f)); // the second's probe (0, 1)
    CHECK(stack.rgba[(10 * 4 + 1) * 4 + 3] == 0.0f);        // beside it nothing
    CHECK((BuildInteriorTexels(two, {1.0f, 0.0f, 0.0f, 0.0f}).size == std::array<int, 3>{0, 0, 0}));

    // Periods baked in different densities: all on the densest's lattice, its probes as they are; between two probes
    // of the coarse one their mean, but for one behind a wall, and for one that is not valid.
    {
        InteriorBox box;
        box.size = {4.0f, 1.0f, 1.0f};
        const auto probe = [](float light_of, bool valid, float open) {
            InteriorLight::Probe p{glm::vec3(light_of), {}, valid};
            p.depth.fill(open);
            return p;
        };
        const auto grid_of = [&](InteriorLight::Probe left, InteriorLight::Probe right) {
            std::array<InteriorBake, 4> bakes;
            bakes[1] = {{2, 1, 1}, {left, right}}; // at x -1 and 1
            bakes[0] = {{4, 1, 1},
                        {probe(5, true, 9), probe(6, true, 9), probe(7, false, 9), probe(8, true, 9)}}; // -1.5 .. 1.5
            return InteriorGrid(box, bakes, 1, {0, 200}, 1);
        };
        const InteriorLight::Grid open = grid_of(probe(1, true, 9), probe(3, true, 9));
        CHECK((open.dims == std::array<int, 3>{4, 1, 1} && open.periods[1].size() == 4 && open.periods[2].empty()));
        if (open.periods[1].size() != 4 || open.sight.size() != 4)
            return;
        CHECK(open.periods[0][1].dc.x == 6.0f);
        CHECK(Near(open.periods[1][0].dc.x, 1.0f, 1e-6f) && Near(open.periods[1][1].dc.x, 1.5f, 1e-6f) &&
              Near(open.periods[1][3].dc.x, 3.0f, 1e-6f));
        CHECK(!open.periods[1][2].valid && open.periods[1][1].valid);
        CHECK(open.sight[0] == 0 && open.sight[1] == 50 && open.sight[3] == 200);
        // The right probe's surroundings are 0.5 m deep: the wall between them hides it.
        CHECK(Near(grid_of(probe(1, true, 9), probe(3, true, 0.5f)).periods[1][1].dc.x, 1.0f + 2.0f * 0.0125f / 0.7625f,
                   1e-5f));
        CHECK(Near(grid_of(probe(1, true, 9), probe(3, false, 9)).periods[1][1].dc.x, 1.0f, 1e-6f));
    }

    // Windows from the good_rays locators: four corners a window, a reversed one lights the other side; what is not
    // a corner, and a window that is not a flat convex quad of four, are said and left out.
    const std::vector<std::pair<std::string, glm::vec3>> rays{{"ray_02_1", {-1, -1, 0}},
                                                              {"ray_02_2", {1, -1, 0}},
                                                              {"ray_02_3", {1, 1, 0}},
                                                              {"ray_02_4", {-1, 1, 0}},
                                                              {"ray_7_1", {4, -1, 0}},
                                                              {"ray_7_2", {6, -1, 0}},
                                                              {"ray_7_3", {6, 1, 0}},
                                                              {"ray_7_4", {4, 1, 0}},
                                                              {"ray_9_1", {0, 0, 0}},
                                                              {"ray_9_2", {0, 0, 0}},
                                                              {"lamp_1", {0, 0, 0}},
                                                              {"ray_x_1", {0, 0, 0}},
                                                              // bent, dented and with a corner twice
                                                              {"ray_3_1", {-1, -1, 0}},
                                                              {"ray_3_2", {1, -1, 0}},
                                                              {"ray_3_3", {1, 1, 0}},
                                                              {"ray_3_4", {-1, 1, 0.1f}},
                                                              {"ray_4_1", {-1, -1, 0}},
                                                              {"ray_4_2", {1, -1, 0}},
                                                              {"ray_4_3", {-0.5f, -0.5f, 0}},
                                                              {"ray_4_4", {-1, 1, 0}},
                                                              {"ray_5_1", {-1, -1, 0}},
                                                              {"ray_5_2", {1, -1, 0}},
                                                              {"ray_5_3", {1, 1, 0}},
                                                              {"ray_5_4", {-1, 1, 0}},
                                                              {"ray_5_4", {-1, 1, 0}}};
    const int reversed[] = {7};
    const InteriorWindowSet found = InteriorWindows(rays, reversed);
    light.windows = found.windows;
    CHECK(found.strays.size() + found.left_out.size() == 6);
    // The game's bake that counts the windows left (its grids without windows say nothing) left out the same ones.
    const int agree[] = {2, 0, 2}, differ[] = {2, 3}, silent[] = {0};
    CHECK(WindowsAsBaked(light.windows.size(), agree));
    CHECK(!WindowsAsBaked(light.windows.size(), differ));
    CHECK(!WindowsAsBaked(light.windows.size(), silent));
    CHECK(light.windows.size() == 2);
    if (light.windows.size() != 2)
        return;
    // A 2 x 2 m window a metre in front of a surface that faces its middle fills 0.5541 of its hemisphere (the
    // view factor of a point to a parallel square, four corner terms of 0.13853).
    const InteriorLight::Window &square = light.windows[0];
    CHECK(Near(WindowFormFactor(square, 10.0f, {0, 0, 1}, {0, 0, -1}), 0.5541f, 2e-4f));
    CHECK(WindowFormFactor(square, 10.0f, {0, 0, -1}, {0, 0, 1}) == 0.0f);          // behind the window
    CHECK(WindowFormFactor(square, 10.0f, {0, 0, 1}, {0, 0, 1}) == 0.0f);           // a surface that faces away
    CHECK(WindowFormFactor(light.windows[1], 10.0f, {5, 0, -1}, {0, 0, 1}) > 0.5f); // the reversed one lights -z
    // A floor under it sees the half above its plane; the light ends at the corners' distance plus the reach.
    const float floor_share = WindowFormFactor(square, 10.0f, {0, 0, 1}, {0, 1, 0});
    CHECK((floor_share > 0.05f && floor_share < 0.2f));
    const float bound = std::sqrt(2.0f) + 3.0f;
    CHECK(WindowFormFactor(square, 3.0f, {0, 0, bound + 0.01f}, {0, 0, -1}) == 0.0f);
    CHECK(WindowFormFactor(square, 3.0f, {0, 0, 0.9f * bound}, {0, 0, -1}) > 0.0f);
    // The frame's rows: the day's intensity on the sky's colour at its brightest channel 1, the nearest windows.
    light.window_day = {20.0f, 2.0f};
    light.window_night = {2.0f, 5.0f};
    const auto rows = PackInteriorWindows(light, {5, 0, -1}, 1.0f, {0.1f, 0.2f, 0.4f}, 1);
    CHECK(rows.size() == 5);
    if (rows.size() != 5)
        return;
    CHECK(Near(rows[0][0], 0.25f, 1e-6f) && Near(rows[0][2], 1.0f, 1e-6f) && rows[0][3] == 20.0f);
    CHECK(rows[2][3] == 1.0f); // the second window of the list
    CHECK(rows[1][0] == 4.0f); // the window beside the eye, not the first of the list
    CHECK(Near(rows[1][3], std::sqrt(2.0f) + 2.0f, 1e-5f));
    CHECK(Near(PackInteriorWindows(light, {0, 0, 0}, 0.0f, {1, 1, 1}, 8)[0][3], 2.0f, 1e-6f)); // by night
    light.window_day = light.window_night = {};
    CHECK(PackInteriorWindows(light, {0, 0, 0}, 1.0f, {1, 1, 1}, 8).size() == 1); // no light: no windows
}

// A beam of daylight from a window: where it goes, how strong it is, and that it ends softly at its sides.
void CheckWindowRays()
{
    // 2 x 2 m in the plane z = 0 about (0, 2, 0), lighting the side of +z.
    const InteriorLight::Window window{{glm::vec3(-1, 1, 0), {1, 1, 0}, {1, 3, 0}, {-1, 3, 0}}};
    CHECK(!MakeWindowRay(window, {0, 1, 0}, 1.0f, 0.0f));                  // by night
    const glm::vec3 behind = glm::normalize(glm::vec3(0.5f, 0.8f, -1.0f)); // the sun outside, before the window
    const auto sunny = MakeWindowRay(window, behind, 1.0f, 1.0f);
    const auto away = MakeWindowRay(window, {behind.x, behind.y, -behind.z}, 1.0f, 1.0f);
    const auto grey = MakeWindowRay(window, behind, 0.0f, 1.0f);
    CHECK((sunny && away && grey));
    if (!sunny || !away || !grey)
        return;
    CHECK((Near(sunny->light, 1.0f, 1e-5f) && away->light < 0.5f && Near(grey->light, away->light, 1e-5f)));
    CHECK(Near(MakeWindowRay(window, behind, 1.0f, 0.5f)->light, 0.5f, 1e-5f));
    // The sun's beam follows its rays; the sky's goes straight in, a little down.
    const glm::vec3 middle(0, 2, 0);
    CHECK(WindowRayAt(*sunny, middle - 0.1f * behind) > 0.9f);
    CHECK(WindowRayAt(*sunny, middle - 3.0f * behind) > 0.05f);
    CHECK(WindowRayAt(*sunny, middle - 3.0f * behind) < WindowRayAt(*sunny, middle - 1.0f * behind));
    CHECK(WindowRayAt(*sunny, middle - (kWindowRayLength + 0.01f) * behind) == 0.0f);
    CHECK(WindowRayAt(*sunny, middle + 0.1f * behind) == 0.0f); // outside
    CHECK(WindowRayAt(*grey, {0, 1.5f, 1}) > WindowRayAt(*grey, {0, 2.5f, 1}));
    CHECK((WindowRayAt(*grey, {-0.97f, 1.9f, 0.1f}) < 0.1f * WindowRayAt(*grey, {0, 1.9f, 0.1f})));
    // The drawn body holds the lit one.
    glm::vec3 low(1e9f), high(-1e9f);
    for (const glm::vec3 &corner : sunny->corners)
        low = glm::min(low, corner), high = glm::max(high, corner);
    CHECK((Near(low.z, 0.0f, 1e-5f) && Near(high.z, -kWindowRayLength * behind.z, 1e-4f)));
}

// A lamp's glow: what of its surface shines by its emission map and where that lies in the picture; a point's shape.
void CheckHaloShape()
{
    // A 1 x 1 m square, half a metre of it up from the bottom white on the map, the rest black.
    TexturePixels map;
    map.width = map.height = 8;
    map.srgb.assign(8 * 8 * 3, 0);
    std::fill_n(map.srgb.begin(), 8 * 4 * 3, uint8_t(255));
    const HaloTriangle square[] = {{{glm::vec3{0, 0, 0}, {1, 0, 0}, {1, 1, 0}}, {glm::vec2{0, 0}, {1, 0}, {1, 1}}},
                                   {{glm::vec3{0, 0, 0}, {1, 1, 0}, {0, 1, 0}}, {glm::vec2{0, 0}, {1, 1}, {0, 1}}}};
    const std::optional<HaloSurface> lit = MeasureHaloSurface(square, map);
    // What shines is the half of the square the map lights, not the square.
    CHECK(lit && glm::distance(lit->lo, glm::vec3(0.0f)) < 0.01f && Near(lit->hi.x, 1.0f, 0.01f) && lit->hi.y > 0.45f &&
          lit->hi.y < 0.65f && lit->hi.z == 0.0f);
    std::ranges::fill(map.srgb, uint8_t(0));
    CHECK(!MeasureHaloSurface(square, map));

    // A lamp of 1 m, 10 m ahead of a camera of 90 degrees: a tenth of the picture and 3.5 of the glow's size round it.
    const HaloSurface lamp{glm::vec3(-0.5f), glm::vec3(0.5f)};
    const auto ahead = [](float x, float z) {
        return std::array<float, 16>{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, x, 0, z, z};
    };
    const std::optional<HaloRegion> middle = SurfaceHaloRegion(lamp, ahead(0.0f, 10.0f), 0.2f, {1.0f, 1.0f});
    CHECK(middle && Near(middle->deviation.x, 0.02f, 1e-6f) && Near(middle->hi.x, 0.5f / 9.5f + 0.07f, 1e-5f) &&
          Near(middle->lo.y, -middle->hi.x, 1e-6f));
    // Past the picture's side only what is in it counts; behind the camera there is none.
    const std::optional<HaloRegion> side = SurfaceHaloRegion(lamp, ahead(10.0f, 10.0f), 0.2f, {1.0f, 1.0f});
    CHECK(side && Near(side->hi.x, 1.07f, 1e-5f) && side->lo.x < 1.0f - 0.07f);
    CHECK(!SurfaceHaloRegion(lamp, ahead(20.0f, 10.0f), 0.2f, {1.0f, 1.0f}));
    CHECK(!SurfaceHaloRegion(lamp, ahead(0.0f, -10.0f), 0.2f, {1.0f, 1.0f}));
    const auto glow = [](const HaloShape &h, float d) {
        return h.core * std::exp(-h.core_rate * d * d) + h.wide * std::exp(-h.wide_rate * d * d);
    };
    // Round a point.
    const HaloShape point = MakeHaloShape(0.74f);
    CHECK(Near(glow(point, 0.0f), 1.16f, 1e-6f));
    CHECK(Near(glow(point, 0.74f), std::exp(-3.0f) + 0.16f * std::exp(-0.5f), 1e-6f));
    // Far off, narrower than a texel of its target, a glow is drawn wider and as much fainter: the same light.
    const HaloShape far = HaloAtLeast(point, 0.5f);
    CHECK(Near(far.core_rate, 2.0f, 1e-5f) && Near(far.core / far.core_rate, point.core / point.core_rate, 1e-5f));
    CHECK(Near(far.wide_rate, point.wide_rate, 1e-6f) && Near(far.wide, point.wide, 1e-6f));
    // A candelabrum's three candles, each near its neighbour, glow as one, in their middle; two ends of a stand apart.
    const std::array<glm::vec3, 3> candles{{{0.0f, 0.4f, 0.0f}, {0.2f, 0.4f, 0.0f}, {-0.2f, 0.4f, 0.0f}}};
    const std::vector<glm::vec3> one = HaloPoints(candles, 0.25f), apart = HaloPoints(candles, 0.1f);
    CHECK((one.size() == 1 && glm::distance(one[0], glm::vec3(0.0f, 0.4f, 0.0f)) < 1e-6f));
    CHECK((apart.size() == 3 && HaloPoints({}, 0.25f).empty()));
}

void CheckLampShadows()
{
    const LightShape candle_shape = ShapeOfGameLight(15.0f, 0.5f, 0.0f, 1.5f, LightFalloff{});
    const Lamp candle{
        {1.0f, 2.0f, 1.0f}, {2.2f, 1.5f, 0.5f}, candle_shape.range, candle_shape.intensity, candle_shape.core};
    // The lamp grid: a cell holds the lamps whose radius reaches it, the strongest there first; cells no lamp reaches
    // hold none; a cell that more lamps reach than it holds keeps the strongest and is counted.
    {
        std::vector<Lamp> row;
        for (int i = 0; i < 3; ++i)
            row.push_back({{2.5f + 5.0f * static_cast<float>(i), 1.5f, 2.5f}, {2.0f, 2.0f, 2.0f}, 3.0f, 0.3f, 0.4f});
        const std::vector<float> far(12, 100.0f);
        const LampGrid grid = BuildLampGrid(row, far, {0.0f, 0.0f, 0.0f}, {15.0f, 3.0f, 5.0f}, 1.0f, 64, 16);
        CHECK(grid.nx == 15 && grid.ny == 3 && grid.nz == 5 && grid.rgba.size() == 2u * 15 * 3 * 5 * 4 &&
              grid.overflow_cells == 0);
        const auto cell = [&](int x, int y, int z, int k) {
            return grid
                .rgba[((static_cast<size_t>(z) * grid.ny + y) * (2 * grid.nx) + x + (k / 4) * grid.nx) * 4 + k % 4];
        };
        CHECK(cell(2, 1, 2, 0) == 1 && cell(2, 1, 2, 1) == 0);                          // the first lamp's own cell
        CHECK(cell(7, 1, 2, 0) == 2 && cell(12, 1, 2, 0) == 3);                         // the second and the third
        CHECK(cell(5, 1, 2, 0) != 0 && cell(5, 1, 2, 1) != 0 && cell(5, 1, 2, 2) == 0); // between two: both
        CHECK(cell(4, 1, 2, 0) == 1 && cell(4, 1, 2, 1) == 2); // nearer the first: it comes first
        std::vector<Lamp> crowd(12, row[0]);
        crowd[11].color = {9.0f, 9.0f, 9.0f}; // the strongest, last in the list
        const LampGrid full = BuildLampGrid(crowd, far, {0.0f, 0.0f, 0.0f}, {5.0f, 3.0f, 5.0f}, 1.0f, 64, 16);
        CHECK(full.max_lamps == 12 && full.overflow_cells > 0);
        const size_t texel = (static_cast<size_t>(2) * full.ny + 1) * (2 * full.nx) + 2;
        CHECK(full.rgba[texel * 4] == 12 && full.rgba[(texel + full.nx) * 4 + 3] != 0);
        // A lamp with radius 0 (a free slot) is in no cell.
        row[1].range = 0.0f;
        const LampGrid without = BuildLampGrid(row, far, {0.0f, 0.0f, 0.0f}, {15.0f, 3.0f, 5.0f}, 1.0f, 64, 16);
        for (size_t i = 0; i < without.rgba.size(); ++i)
            CHECK(without.rgba[i] != 2);
        // A hall larger than the grid holds cells: larger cells, the same coverage.
        const LampGrid hall = BuildLampGrid(row, far, {0.0f, 0.0f, 0.0f}, {200.0f, 3.0f, 5.0f}, 1.0f, 64, 16);
        CHECK(hall.nx == 64 && Near(hall.cell[0], 200.0f / 64.0f, 1e-4f));
        // A lamp is listed only as far as its light counts (its reach), not over its whole radius.
        const std::vector<float> short_reach = {1.2f, 100.0f, 100.0f};
        const LampGrid gated = BuildLampGrid(row, short_reach, {0.0f, 0.0f, 0.0f}, {15.0f, 3.0f, 5.0f}, 1.0f, 64, 16);
        const auto gated_cell = [&](int x, int y, int z, int k) {
            return gated
                .rgba[((static_cast<size_t>(z) * gated.ny + y) * (2 * gated.nx) + x + (k / 4) * gated.nx) * 4 + k % 4];
        };
        CHECK(gated_cell(2, 1, 2, 0) == 1 && gated_cell(4, 1, 2, 0) == 0 && cell(4, 1, 2, 0) == 1);
    }

    // The reach of a lamp: where its strongest channel's gamma-space light falls under the level; within its range,
    // farther for a brighter lamp, and the light there is the level.
    {
        const float reach = LampReach(candle, kLampNegligible);
        CHECK(reach > 0.0f && reach < candle.range);
        CHECK(Near(2.2f * LightFalloffGammaAt(ShapeOf(candle), reach), kLampNegligible, 1e-4f));
        Lamp bright = candle;
        bright.color = {4.4f, 3.0f, 1.0f};
        CHECK(LampReach(bright, kLampNegligible) > reach && LampReach(bright, kLampNegligible) <= candle.range);
        Lamp dark = candle;
        dark.color = {0.0f, 0.0f, 0.0f};
        CHECK(LampReach(dark, kLampNegligible) == 0.0f);
    }

    // A lamp's weight in the picture: nearness and strength in one number, more where the camera looks, nothing
    // beyond the room's walls or the sight.
    {
        // A camera at the origin looking along +z with a 90 x 60 degree field, as a D3D device holds it.
        std::array<float, 16> view{}, projection{};
        view[0] = view[5] = view[10] = view[15] = 1.0f;
        projection[0] = 1.0f;
        projection[5] = 1.0f / std::tan(glm::radians(30.0f));
        const LampView seen = LampViewOf(view, projection, glm::vec3(0.0f));
        CHECK(Near(seen.forward[2], 1.0f, 1e-6f) && Near(seen.tan_x, 1.0f, 1e-6f) &&
              Near(seen.tan_y, std::tan(glm::radians(30.0f)), 1e-5f));
        const float reach = LampReach(candle, kLampNegligible);
        const auto at = [&](glm::vec3 p, float strength) {
            Lamp l = candle;
            l.position = p;
            l.color *= strength;
            return LampScore(l, LampReach(l, kLampNegligible), seen);
        };
        const float ahead = at({0.0f, 0.0f, 8.0f}, 1.0f);
        CHECK(ahead > 0.0f);
        // Nearer weighs more; stronger weighs more: a lamp four times as strong twice as far ahead weighs more than
        // the weak near one (the distance rule alone had the near one first).
        CHECK(at({0.0f, 0.0f, 4.0f}, 1.0f) > ahead);
        CHECK(at({0.0f, 0.0f, 16.0f}, 4.0f) > at({0.0f, 0.0f, 8.0f}, 1.0f));
        // Behind the camera, its light far from the view: only the part of the weight that does not depend on it.
        CHECK(Near(at({0.0f, 0.0f, -4.0f * reach}, 1.0f) / at({0.0f, 0.0f, 4.0f * reach}, 1.0f), kLampOffView, 1e-3f));
        // Beyond the sight: nothing.
        CHECK(at({0.0f, 0.0f, seen.sight + reach + 1.0f}, 100.0f) == 0.0f);
        // In a room the lamps beyond its walls weigh nothing; one at its wall weighs part.
        LampView room = seen;
        room.room = true;
        room.lo = {-5.0f, -5.0f, -5.0f};
        room.hi = {5.0f, 5.0f, 5.0f};
        Lamp outside = candle;
        outside.position = {0.0f, 0.0f, 5.0f + reach + 0.5f};
        CHECK(LampScore(outside, reach, room) == 0.0f && LampScore(outside, reach, seen) > 0.0f);
        outside.position = {0.0f, 0.0f, 5.0f};
        CHECK(LampScore(outside, reach, room) > 0.0f &&
              LampScore(outside, reach, room) < LampScore(outside, reach, seen));
        // A lamp that lights nothing weighs nothing.
        CHECK(LampScore(candle, 0.0f, seen) == 0.0f);
    }

    // The slots' choice: free slots to the best, a holder keeps its slot until another weighs kLampTakeOver times
    // more, a holder that weighs nothing leaves.
    {
        const std::vector<float> score = {1.0f, 3.0f, 2.0f, 0.0f, 3.5f};
        LampChoice c = ChooseLamps(score, std::vector<int>{}, 2);
        CHECK((c.take == std::vector<int>{4, 1}) && c.drop.empty());
        c = ChooseLamps(score, std::vector<int>{0, 2}, 2); // 4 (3.5) is not four times 0 (1): both stay
        CHECK(c.take.empty() && c.drop.empty());
        const std::vector<float> strong = {1.0f, 3.0f, 2.0f, 0.0f, 9.0f};
        c = ChooseLamps(strong, std::vector<int>{0, 2}, 2); // 9 > 4 x 1: it takes the weakest's slot
        CHECK((c.take == std::vector<int>{4}) && (c.drop == std::vector<int>{0}));
        c = ChooseLamps(score, std::vector<int>{3, 2}, 2); // 3 weighs nothing now: it leaves, the best takes its slot
        CHECK((c.drop == std::vector<int>{3}) && (c.take == std::vector<int>{4}));
        c = ChooseLamps(score, std::vector<int>{2}, 3); // free slots: the best two of the rest
        CHECK((c.take == std::vector<int>{4, 1}) && c.drop.empty());
    }

    // The still triangles a lamp can shadow with: those that touch its sphere, found through the triangle grid; the
    // same list as testing every triangle, for a lamp anywhere (a carried lantern asks every frame).
    {
        std::vector<glm::vec3> p;
        std::vector<uint32_t> idx;
        AddBox(p, idx, {-0.5f, 0.0f, -0.5f}, {0.5f, 1.0f, 0.5f});      // at the lamp
        AddBox(p, idx, {20.0f, 0.0f, -0.5f}, {21.0f, 1.0f, 0.5f});     // far away
        AddBox(p, idx, {-30.0f, -1.0f, -30.0f}, {30.0f, 0.0f, 30.0f}); // a floor far larger than the lamp's reach
        for (int i = 0; i < 40; ++i)                                   // furniture all over the floor
        {
            const float x = -28.0f + 1.4f * static_cast<float>(i), z = 25.0f * std::sin(1.7f * static_cast<float>(i));
            AddBox(p, idx, {x, 0.0f, z}, {x + 0.8f, 0.9f, z + 0.8f});
        }
        const TriangleGrid grid = BuildTriangleGrid(p, idx, 4.0f);
        CHECK(grid.count == idx.size() / 3 && grid.size[0] >= 15 && grid.size[0] <= kTriangleGridCells &&
              grid.size[1] == 1);
        std::vector<uint32_t> near, seen;
        TrianglesInSphere(grid, idx, {0.0f, 2.0f, 0.0f}, 4.0f, near, seen);
        CHECK(near.size() % 3 == 0 && near.size() >= 36 + 6 && near.size() < idx.size());
        bool far_box = false, floor_top = false;
        for (const uint32_t i : near)
        {
            far_box |= i >= 8 && i < 16;
            floor_top |= i >= 16 && i < 24;
        }
        CHECK(!far_box && floor_top);
        bool same = true;
        for (int probe = 0; probe < 60; ++probe)
        {
            const glm::vec3 lamp{-29.0f + static_cast<float>(probe), 1.5f,
                                 20.0f * std::cos(0.9f * static_cast<float>(probe))};
            const float reach = 1.0f + 0.2f * static_cast<float>(probe % 30);
            std::vector<uint32_t> expected, got;
            for (size_t t = 0; t + 2 < idx.size(); t += 3)
            {
                glm::vec3 lo = p[idx[t]], hi = p[idx[t]];
                for (int v = 1; v < 3; ++v)
                    for (int k = 0; k < 3; ++k)
                    {
                        lo[k] = std::min(lo[k], p[idx[t + v]][k]);
                        hi[k] = std::max(hi[k], p[idx[t + v]][k]);
                    }
                float d2 = 0.0f;
                for (int k = 0; k < 3; ++k)
                {
                    const float nearest = std::clamp(lamp[k], lo[k], hi[k]);
                    d2 += (nearest - lamp[k]) * (nearest - lamp[k]);
                }
                if (d2 <= reach * reach)
                    expected.insert(expected.end(), {idx[t], idx[t + 1], idx[t + 2]});
            }
            TrianglesInSphere(grid, idx, lamp, reach, got, seen);
            same &= got == expected;
        }
        CHECK(same);
        // Nothing for a lamp outside the place, and for a place without triangles.
        near.clear();
        TrianglesInSphere(grid, idx, {500.0f, 0.0f, 0.0f}, 5.0f, near, seen);
        TrianglesInSphere(BuildTriangleGrid(p, {}, 4.0f), {}, {0.0f, 0.0f, 0.0f}, 5.0f, near, seen);
        CHECK(near.empty());
    }

    // The room light: the baked colours around a point, mostly those of the level surfaces. A room with a bright
    // floor and dark walls and ceiling, one half lit warm: the light where one stands is close to the floor's (the
    // walls count little), the warm half is warm, the upper storey's cell is darker, and it is the same every time.
    {
        std::vector<glm::vec3> p;
        std::vector<uint32_t> idx;
        AddBox(p, idx, {0.0f, 0.0f, 0.0f}, {12.0f, 6.0f, 6.0f});
        std::vector<uint32_t> colors(p.size());
        for (size_t i = 0; i < p.size(); ++i)
        {
            const uint32_t level = p[i][1] < 1.0f ? 160u : 60u;
            const uint32_t blue = p[i][0] < 6.0f ? level / 3u : level;
            colors[i] = 0xff000000u | (level << 16) | (level << 8) | blue;
        }
        const RoomLight room =
            BuildRoomLight(p, colors, idx, {0.0f, -0.5f, 0.0f}, {12.0f, 8.5f, 6.0f}, 1.5f, 3.0f, 48, 12);
        CHECK(room.nx == 8 && room.ny == 3 && room.nz == 4 && room.rgba.size() == 8u * 3 * 4 * 4);
        const auto at = [&](int x, int y, int z, int ch) {
            return room.rgba[((static_cast<size_t>(z) * room.ny + y) * room.nx + x) * 4 + ch];
        };
        CHECK(at(4, 0, 2, 0) > 110 && at(4, 0, 2, 0) <= 160); // where one stands: near the floor's 160, above the mean
        CHECK(at(4, 0, 2, 0) > at(4, 2, 2, 0) + 40);          // under the ceiling it is the ceiling's
        CHECK(at(1, 0, 1, 2) + 20 < at(6, 0, 1, 2));          // the warm half has less blue
        const RoomLight again =
            BuildRoomLight(p, colors, idx, {0.0f, -0.5f, 0.0f}, {12.0f, 8.5f, 6.0f}, 1.5f, 3.0f, 48, 12);
        CHECK(again.rgba == room.rgba);
        CHECK(
            BuildRoomLight(p, colors, idx, {50.0f, 0.0f, 0.0f}, {60.0f, 6.0f, 6.0f}, 1.5f, 3.0f, 48, 12).rgba.empty());
    }

    // Caster side (face view-projection + tile, the distance fs_ff_lamp_caster writes) and receiver side
    // (LampFaceCoord, the distance to the lamp) agree on atlas position and distance in every face, and the guard
    // band keeps points of a face inside its tile.
    const glm::vec3 lamp{0.5f, 2.0f, -1.0f};
    const float far_plane = 12.0f;
    const int columns = 6, rows = 4;
    int faces_seen = 0;
    for (int i = 0; i < 200; ++i)
    {
        const float a = static_cast<float>(i) * 2.399963f, y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / 200.0f;
        const float r = std::sqrt(1.0f - y * y), distance = 0.05f + 0.05f * static_cast<float>(i % 100);
        const glm::vec3 p{lamp[0] + r * std::cos(a) * distance, lamp[1] + y * distance,
                          lamp[2] + r * std::sin(a) * distance};
        for (const int slot : {0, 3})
        {
            const LampFaceSample s = LampFaceCoord(lamp, p, slot, columns, rows);
            faces_seen |= 1 << s.face;
            const auto vp = LampFaceViewProj(lamp, s.face, far_plane);
            const auto tile_clip = TileClip(LampAtlasTile(slot, s.face, columns, rows));
            float clip[4], atlas[4];
            for (int j = 0; j < 4; ++j)
                clip[j] = p[0] * vp[j] + p[1] * vp[4 + j] + p[2] * vp[8 + j] + vp[12 + j];
            for (int j = 0; j < 4; ++j)
                atlas[j] = clip[0] * tile_clip[j] + clip[1] * tile_clip[4 + j] + clip[2] * tile_clip[8 + j] +
                           clip[3] * tile_clip[12 + j];
            const float x = atlas[0] / atlas[3] * 0.5f + 0.5f, yy = 0.5f - atlas[1] / atlas[3] * 0.5f;
            CHECK(Near(x, s.x, 1e-4f) && Near(yy, s.y, 1e-4f));
            CHECK(Near(LampCasterDistance(clip[0], clip[1], clip[3]), distance, 1e-3f));
            // The depth the face stores (its own projection) is the one the receiver computes from the distance
            // along the face's axis.
            CHECK(Near(LampFaceDepth(clip[3], far_plane), clip[2] / clip[3], 1e-5f));
            // In front of the near plane (a table top 15 cm under its candle, a wall 3 cm behind its sconce).
            CHECK(clip[3] > kLampShadowNear && clip[2] / clip[3] > 0.0f && clip[2] / clip[3] < 1.0f);
            const AtlasTile t = LampAtlasTile(slot, s.face, columns, rows);
            const float margin = 0.5f * (1.0f - 1.0f / kLampFaceGuard) * t.sx * 0.99f;
            CHECK(s.x >= t.x0 + margin && s.x <= t.x0 + t.sx - margin && s.y >= t.y0 && s.y <= t.y0 + t.sy);
        }
    }
    CHECK(faces_seen == 63);
    // A character 2 m in front of the lamp on +Z is in that face only; one straddling the edge in two; one at the
    // lamp in all six.
    int in_faces = 0, edge_faces = 0, at_lamp = 0;
    for (int f = 0; f < 6; ++f)
    {
        in_faces += SphereInLampFace(lamp, f, {lamp[0], lamp[1], lamp[2] + 2.0f}, 0.4f) ? 1 : 0;
        edge_faces += SphereInLampFace(lamp, f, {lamp[0] + 2.0f, lamp[1], lamp[2] + 2.0f}, 0.4f) ? 1 : 0;
        at_lamp += SphereInLampFace(lamp, f, lamp, 0.4f) ? 1 : 0;
    }
    CHECK(in_faces == 1 && edge_faces == 2 && at_lamp == 6);

    // The still triangles sorted into the faces: a floor quad under the lamp lands in the down face (and the side
    // faces its corners reach), never in the up face; a small triangle next to the flame is in the holder lists,
    // the floor not.
    {
        const std::vector<glm::vec3> p = {{-1.0f, 0.0f, -1.0f}, {1.0f, 0.0f, -1.0f},  {1.0f, 0.0f, 1.0f},
                                          {-1.0f, 0.0f, 1.0f},  {0.55f, 2.0f, -1.0f}, {0.6f, 2.0f, -1.0f},
                                          {0.55f, 2.05f, -1.0f}};
        const std::vector<uint32_t> idx = {0, 1, 2, 0, 2, 3, 4, 5, 6};
        LampFaceLists lists;
        SplitByLampFace(p, idx, lamp, 0.12f, lists);
        const auto count = [&](int face, int near) {
            return (lists.first[face * 2 + near + 1] - lists.first[face * 2 + near]) / 3;
        };
        CHECK(count(3, 0) == 2 && count(2, 0) == 0);
        int near = 0;
        for (int f = 0; f < 6; ++f)
        {
            near += static_cast<int>(count(f, 1));
            for (uint32_t i = lists.first[f * 2 + 1]; i < lists.first[f * 2 + 2]; ++i)
                CHECK(lists.indices[i] >= 4); // only the triangle by the flame
        }
        CHECK(near >= 1 && lists.first[12] == lists.indices.size());
    }
}

// Materials whose texture alpha cuts holes (fx/cutout.hpp): the CPU passes cut what the colour pass's alpha test cuts.
void CheckCutout()
{
    // The alpha of a checkerboard of 8 x 8 squares, 255 / 0, and of an opaque image.
    const int n = 64;
    std::vector<uint8_t> checker(static_cast<size_t>(n) * n, 255), solid(static_cast<size_t>(n) * n, 255);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            checker[static_cast<size_t>(y) * n + x] = ((x / 8 + y / 8) & 1) ? 0 : 255;
    const float reference = 160.0f / 255.0f;
    AlphaMask mask, none;
    CHECK(MakeAlphaMask(std::vector<uint8_t>(checker), n, n, reference, mask) && mask.width == n &&
          mask.alpha == checker);
    CHECK(!MakeAlphaMask(std::vector<uint8_t>(solid), n, n, reference, none) && none.alpha.empty()); // no holes: whole
    solid[0] = 0; // one transparent texel in 4096 is not a cut-out
    CHECK(!MakeAlphaMask(std::move(solid), n, n, reference, none));
    CHECK(mask.At(0.06f, 0.06f) == 1.0f && mask.At(0.19f, 0.06f) == 0.0f && mask.At(1.06f, -0.94f) == 1.0f); // wraps
}

void CheckSunFit()
{
    // A 40 x 40 m square with three houses; its "lightmap" is dark where the houses shade it from a sun 200° round
    // and 60° up, with some noise. The fit finds that sun, not the one of the hour.
    std::vector<glm::vec3> p;
    std::vector<uint32_t> idx;
    AddBox(p, idx, {-8.0f, 0.0f, -6.0f}, {-2.0f, 6.0f, 0.0f});
    AddBox(p, idx, {4.0f, 0.0f, 3.0f}, {9.0f, 9.0f, 7.0f});
    AddBox(p, idx, {-3.0f, 0.0f, 8.0f}, {1.0f, 4.0f, 12.0f});
    const Occluders occluders(p, idx);
    const float az = 200.0f * 0.017453293f, el = 60.0f * 0.017453293f;
    const glm::vec3 baked{std::cos(el) * std::sin(az), std::sin(el), std::cos(el) * std::cos(az)};
    std::vector<SunFitSample> samples;
    uint32_t seed = 7;
    auto random = [&] {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>(seed >> 8) / 16777216.0f;
    };
    for (int i = 0; i < 1500; ++i)
    {
        const glm::vec3 q{-20.0f + 40.0f * random(), 0.0f, -20.0f + 40.0f * random()};
        const bool shade = occluders.Occluded({q[0], 0.05f, q[2]}, baked, 200.0f);
        samples.push_back({q, (shade ? 0.25f : 0.7f) + 0.15f * (random() - 0.5f)});
    }
    const SunFit fit = FitBakedSun(occluders, samples, 200.0f, 4);
    const float off =
        std::acos(std::clamp(fit.dir[0] * baked[0] + fit.dir[1] * baked[1] + fit.dir[2] * baked[2], -1.0f, 1.0f)) *
        57.29578f;
    std::printf("sun fit: %.1f° off the bake, r %.2f, %.0f %% shaded\n", off, fit.r, 100.0f * fit.shadowed);
    CHECK(fit.valid && off < 3.0f && fit.r > 0.9f);
    CHECK(!FitBakedSun(occluders, {}).valid); // no samples: no direction
}

void CheckTownLight()
{
    // A 20 x 20 m square (its lightmap: u = (x + 10) / 20, v = (z + 10) / 20) and a 4 m cube in the middle. The sun
    // from 45° up in the west (-x): the cube's shadow falls east of it.
    std::vector<glm::vec3> p{
        {-10.0f, 0.0f, -10.0f}, {10.0f, 0.0f, -10.0f}, {10.0f, 0.0f, 10.0f}, {-10.0f, 0.0f, 10.0f}};
    std::vector<std::array<float, 2>> uv{{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    std::vector<uint32_t> idx{0, 2, 1, 0, 3, 2};
    std::vector<uint32_t> map{0, 0};
    const LightmapTexels texels = RasterizeLightmap(p, uv, idx, map, 0, 64, 64);
    CHECK(texels.texel.size() == 64 * 64 && texels.gutter.empty()); // the whole square: no gutter left
    std::vector<glm::vec3> occ;
    std::vector<uint32_t> occ_idx;
    AddBox(occ, occ_idx, {-2.0f, 0.0f, -2.0f}, {2.0f, 4.0f, 2.0f});
    const Occluders occluders(occ, occ_idx);
    const glm::vec3 sun{-0.7071f, 0.7071f, 0.0f};
    const std::vector<uint8_t> vis = SunVisibility(occluders, texels, sun, 20.0f / 64.0f, 4, 2);
    // The sky on the texels: read from the place's probes (their near sky), one cell off the ground.
    std::vector<glm::vec3> place = p;
    std::vector<uint32_t> place_idx = idx;
    const uint32_t first_occluder = static_cast<uint32_t>(place.size());
    place.insert(place.end(), occ.begin(), occ.end());
    for (const uint32_t i : occ_idx)
        place_idx.push_back(first_occluder + i);
    ProbeParams probe_params;
    probe_params.cell = 0.5f;
    probe_params.near_sky = 10.0f;
    probe_params.threads = 2;
    const PlaceProbes probes = BakePlaceProbes(occluders, place, place_idx, probe_params);
    const std::vector<uint8_t> sky = TexelSky(texels, probes.visibility, probes.near_sky);
    CHECK(TexelSky(texels, {}, {}) == std::vector<uint8_t>(texels.texel.size(), 255)); // no probes: open
    auto at = [&](const std::vector<uint8_t> &v, float x, float z) {
        const int tx = static_cast<int>((x + 10.0f) / 20.0f * 64.0f),
                  tz = static_cast<int>((z + 10.0f) / 20.0f * 64.0f);
        for (size_t i = 0; i < texels.texel.size(); ++i)
            if (texels.texel[i] == static_cast<uint32_t>(tz * 64 + tx))
                return v[i] / 255.0f;
        return -1.0f;
    };
    std::printf("town light: sun east of the cube %.2f, west %.2f; sky by the cube %.2f, open %.2f\n",
                at(vis, 4.0f, 0.0f), at(vis, -6.0f, 0.0f), at(sky, 2.4f, 0.0f), at(sky, -8.0f, -8.0f));
    CHECK(at(vis, 4.0f, 0.0f) < 0.1f && std::fabs(at(vis, -6.0f, 0.0f) - 0.707f) < 0.01f &&
          at(vis, 8.0f, 6.0f) > 0.69f);
    // A low sun lights the open ground less: 15° up, the cosine.
    const std::vector<uint8_t> low = SunVisibility(occluders, texels, {-0.9659f, 0.2588f, 0.0f}, 20.0f / 64.0f, 4, 2);
    CHECK(std::fabs(at(low, -8.0f, 6.0f) - 0.2588f) < 0.01f);
    CHECK(at(sky, 2.4f, 0.0f) < at(sky, -8.0f, -8.0f) - 0.2f && at(sky, -8.0f, -8.0f) > 0.8f);
    // A "game" lightmap: paint (stripes of grass and sand) under a known light, 0.06 + 0.28 sun + 0.06 sky.
    std::vector<uint8_t> game(64 * 64 * 4, 255);
    for (size_t i = 0; i < texels.texel.size(); ++i)
    {
        const float paint = (texels.texel[i] / 64) % 8 < 4 ? 1.0f : 0.6f;
        const float light = 0.06f + 0.28f * vis[i] / 255.0f + 0.06f * sky[i] / 255.0f;
        for (int ch = 0; ch < 3; ++ch)
            game[texels.texel[i] * 4 + ch] = static_cast<uint8_t>(std::lround(paint * light * 255.0f));
    }
    const TownLightTone tone = CalibrateTownLight(texels, game, vis, sky);
    std::printf("town light tone: %.3f + %.3f sun + %.3f sky (R² %.2f, %u shadow edges)\n", tone.a, tone.b, tone.c,
                tone.r2, tone.edges);
    // The game's shadow depth under open sky (shadowed over lit, the sun 45° up), taken from its edges: the least
    // squares alone (a, c low, b 0.22) would make it shallower.
    const float depth = (tone.a + tone.c) / (tone.a + tone.c + tone.b * 0.7071f);
    CHECK(tone.valid && tone.edges >= 50 && std::fabs(depth - 0.12f / (0.12f + 0.28f * 0.7071f)) < 0.02f);
    // The relight itself runs on the GPU (fx/sun_relight.hpp): tests/renderer_bgfx/sun_relight_check.cpp.
}

std::atomic<int> g_hot_calls{0};
const char *HotTwice()
{
    return g_hot_calls.fetch_add(1) < 3 ? "check: hot" : nullptr;
}

void CheckBakeThermal()
{
    // The bakes' pieces wait while the device is hot and then run all; the result is that of one thread.
    std::vector<int> once(5000, 0), hot(5000, 0);
    ParallelRanges(once.size(), 1, [&](size_t first, size_t last) {
        for (size_t i = first; i < last; ++i)
            once[i] = static_cast<int>(i * 7 % 13);
    });
    SetBakeGate(&HotTwice, 10);
    const auto started = std::chrono::steady_clock::now();
    ParallelRanges(hot.size(), 4, [&](size_t first, size_t last) {
        for (size_t i = first; i < last; ++i)
            hot[i] = static_cast<int>(i * 7 % 13);
    });
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    SetBakeGate(nullptr);
    std::printf("bake thermal: %d status calls, %.0f ms with a pause of 10 ms\n", g_hot_calls.load(), ms);
    CHECK(hot == once && g_hot_calls.load() > 3 && ms >= 10.0);
    // Few heavy items (the sun fit's candidates) still spread over the threads.
    std::atomic<int> pieces{0};
    ParallelRanges(
        8, 4,
        [&](size_t first, size_t last) {
            pieces += 1;
            (void)first;
            (void)last;
        },
        1);
    CHECK(pieces.load() == 8);
}

const char *AlwaysHot()
{
    return "check: always hot";
}

// Waits on progress only: a state that never comes hangs, which run.py reports with the last line printed.
template <class Done> bool WaitFor(Done done)
{
    while (!done())
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    return true;
}

double MsSince(std::chrono::steady_clock::time_point t)
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
}

void CheckBakeCancel()
{
    // The bakes run on their own thread: a bake in the thermal pause (the device stays hot, the pause a minute) is
    // woken and stopped when its owner lets go of it, a bake queued behind it and let go of never runs, the next one
    // runs; ShutdownBakes stops a paused bake and returns; a bake posted after it runs again. The gate is always hot,
    // so a paused bake never ends by itself: a next bake that runs, a shutdown that returns, prove the wake-up. The
    // times are printed, not bounded.
    SetBakeGate(&AlwaysHot, 60000);
    std::atomic<bool> started{false}, finished{false}, queued_ran{false}, marker{false};
    std::atomic<int> pieces{0};
    auto paused_bake = [&] {
        started = true;
        ParallelRanges(1000, 2, [&](size_t, size_t) { ++pieces; }, 1);
        finished = true; // not reached: ParallelRanges throws BakeCancelled
    };
    BakeTicket paused = PostBake("check: paused", paused_bake);
    BakeTicket queued = PostBake("check: queued", [&] { queued_ran = true; });
    CHECK(WaitFor([&] { return started.load(); }));
    std::this_thread::sleep_for(std::chrono::milliseconds(50)); // in the pause by now
    queued.reset();
    auto t = std::chrono::steady_clock::now();
    paused.reset();
    BakeTicket next = PostBake("check: next", [&] { marker = true; });
    CHECK(WaitFor([&] { return marker.load(); }));
    const double cancel_ms = MsSince(t);
    std::printf("bake cancel: the paused bake let go of, the next one ran after %.0f ms; %d pieces, queued ran %d\n",
                cancel_ms, pieces.load(), queued_ran.load() ? 1 : 0);
    CHECK(!finished && pieces == 0 && !queued_ran);

    started = false;
    BakeTicket again = PostBake("check: paused at shutdown", paused_bake);
    CHECK(WaitFor([&] { return started.load(); }));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    t = std::chrono::steady_clock::now();
    ShutdownBakes();
    const double shutdown_ms = MsSince(t);
    std::printf("bake shutdown with a bake in the thermal pause: %.0f ms\n", shutdown_ms);
    CHECK(!finished && pieces == 0);
    SetBakeGate(nullptr);

    marker = false;
    next = PostBake("check: after the shutdown", [&] { marker = true; });
    CHECK(WaitFor([&] { return marker.load(); }));
    ShutdownBakes();
}

void CheckBakeLoads()
{
    // A result in the cache (a bake's load stage) does not wait behind a running bake: the same cache read posted as
    // a plain bake waits for the bake running before it, posted with a load stage it is done while that bake still
    // runs (the long bake holds until it is released, after the load: a load behind it would hang). The load's time
    // is printed, not bounded.
    std::atomic<bool> release{false}, running{false};
    auto long_bake = [&] {
        running = true;
        while (!release)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        running = false;
    };
    constexpr auto kHold = std::chrono::milliseconds(300);
    std::atomic<bool> loaded{false};
    BakeTicket hold = PostBake("check: long bake", long_bake);
    CHECK(WaitFor([&] { return running.load(); }));
    auto t = std::chrono::steady_clock::now();
    BakeTicket plain = PostBake("check: cache read as a bake", [&] { loaded = true; });
    std::this_thread::sleep_for(kHold);
    release = true;
    CHECK(WaitFor([&] { return loaded.load(); }));
    const double plain_ms = MsSince(t);

    release = false;
    loaded = false;
    std::atomic<int> baked{0};
    hold = PostBake("check: long bake", long_bake);
    CHECK(WaitFor([&] { return running.load(); }));
    t = std::chrono::steady_clock::now();
    BakeTicket staged = PostBake("check: cache read as a load", [&](BakeStage stage) {
        if (stage == BakeStage::Bake)
            ++baked;
        loaded = true;
        return true; // found in the cache
    });
    CHECK(WaitFor([&] { return loaded.load(); }));
    const double load_ms = MsSince(t);
    const bool still_running = running.load();
    // Not in the cache: the bake stage follows on the bake thread, after the running bake.
    std::atomic<bool> missed{false};
    BakeTicket miss = PostBake("check: not in the cache", [&](BakeStage stage) {
        if (stage == BakeStage::Load)
            return false;
        missed = true;
        return true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const bool missed_early = missed.load();
    release = true;
    CHECK(WaitFor([&] { return missed.load(); }));
    std::printf("bake loads: a cache read behind a running bake waited %.0f ms as a bake, %.1f ms as a load (the "
                "bake still running: %d); a miss is baked after it (%d)\n",
                plain_ms, load_ms, still_running ? 1 : 0, missed_early ? 0 : 1);
    CHECK(plain_ms >= 300.0 && still_running && baked == 0 && !missed_early);
    ShutdownBakes();
}

// A closed solid with its triangles wound outwards (AddBox winds them inwards): the rays must not care which.
void AddSolid(std::vector<glm::vec3> &p, std::vector<uint32_t> &i, glm::vec3 lo, glm::vec3 hi)
{
    const size_t first = i.size();
    AddBox(p, i, lo, hi);
    for (size_t t = first; t + 2 < i.size(); t += 3)
        std::swap(i[t + 1], i[t + 2]);
}

// The rays of the place's bakes (fx::Occluders over the bvh library) against a test of every triangle.
void CheckOccluders()
{
    // A few hundred random triangles in a 20 m cube, a third of them with a checkerboard cut into them.
    uint32_t seed = 11;
    auto random = [&] {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>(seed >> 8) / 16777216.0f;
    };
    std::vector<glm::vec3> p;
    std::vector<std::array<float, 2>> uv;
    std::vector<uint32_t> idx;
    const int n = 32;
    AlphaMask checker;
    checker.width = checker.height = n;
    checker.alpha.resize(static_cast<size_t>(n) * n);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            checker.alpha[static_cast<size_t>(y) * n + x] = ((x / 4 + y / 4) & 1) ? 0 : 255;
    const auto mask = std::make_shared<const AlphaMask>(checker);
    std::vector<Occluders::Cut> cut;
    for (int t = 0; t < 400; ++t)
    {
        const glm::vec3 c{20.0f * random() - 10.0f, 20.0f * random() - 10.0f, 20.0f * random() - 10.0f};
        for (int k = 0; k < 3; ++k)
        {
            p.push_back({c[0] + 3.0f * random() - 1.5f, c[1] + 3.0f * random() - 1.5f, c[2] + 3.0f * random() - 1.5f});
            uv.push_back({random() * 2.0f, random() * 2.0f});
            idx.push_back(static_cast<uint32_t>(p.size() - 1));
        }
        cut.push_back(t % 3 == 0 ? Occluders::Cut{mask, 0.5f} : Occluders::Cut{});
    }
    idx.insert(idx.end(), {0, 0, 1}); // a triangle without an area: hit by nothing, the numbers of the others stay
    cut.push_back({});
    const Occluders occluders(p, idx, uv, cut);
    CHECK(!occluders.Empty() && occluders.Triangles() == 401 && occluders.Bytes() > 0);
    // Every triangle by Möller-Trumbore, as the uniform grid it replaces tested them.
    auto brute = [&](const glm::vec3 &o, const glm::vec3 &d, float reach, std::span<const uint32_t> ignore) {
        std::optional<Occluders::Hit> best;
        for (uint32_t t = 0; t < 400; ++t)
        {
            const glm::vec3 &a = p[idx[3 * t]], &b = p[idx[3 * t + 1]], &c = p[idx[3 * t + 2]];
            const glm::vec3 e1{b[0] - a[0], b[1] - a[1], b[2] - a[2]}, e2{c[0] - a[0], c[1] - a[1], c[2] - a[2]};
            const glm::vec3 pv{d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0]};
            const float det = e1[0] * pv[0] + e1[1] * pv[1] + e1[2] * pv[2];
            if (std::fabs(det) < 1e-9f)
                continue;
            const glm::vec3 s{o[0] - a[0], o[1] - a[1], o[2] - a[2]};
            const float u = (s[0] * pv[0] + s[1] * pv[1] + s[2] * pv[2]) / det;
            const glm::vec3 q{s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2], s[0] * e1[1] - s[1] * e1[0]};
            const float v = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) / det;
            const float dist = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) / det;
            if (u < 0.0f || v < 0.0f || u + v > 1.0f || dist <= 1e-3f || dist >= reach || (best && dist >= best->t))
                continue;
            if (cut[t].mask)
            {
                const float w = 1.0f - u - v;
                if (cut[t].mask->At(w * uv[idx[3 * t]][0] + u * uv[idx[3 * t + 1]][0] + v * uv[idx[3 * t + 2]][0],
                                    w * uv[idx[3 * t]][1] + u * uv[idx[3 * t + 1]][1] + v * uv[idx[3 * t + 2]][1]) <=
                    0.5f)
                    continue;
            }
            if (std::binary_search(ignore.begin(), ignore.end(), t))
                continue;
            best = Occluders::Hit{dist, t, u, v};
        }
        return best;
    };
    int rays = 0, hits = 0, wrong = 0, wrong_any = 0, through_holes = 0;
    for (int r = 0; r < 4000; ++r)
    {
        const glm::vec3 o{24.0f * random() - 12.0f, 24.0f * random() - 12.0f, 24.0f * random() - 12.0f};
        glm::vec3 d{random() - 0.5f, random() - 0.5f, random() - 0.5f};
        const float l = glm::length(d);
        if (l < 0.05f)
            continue;
        d /= l;
        const float reach = 5.0f + 25.0f * random();
        const std::optional<Occluders::Hit> expected = brute(o, d, reach, {}), found = occluders.Closest(o, d, reach);
        ++rays;
        hits += expected ? 1 : 0;
        // (A ray through a shared edge or a hair from a hole's rim may differ: none of these triangles share edges,
        // and the count below allows a few rim cases.)
        if (expected.has_value() != found.has_value() ||
            (expected && (expected->triangle != found->triangle || !Near(expected->t, found->t, 1e-3f) ||
                          !Near(expected->u, found->u, 1e-3f) || !Near(expected->v, found->v, 1e-3f))))
            ++wrong;
        if (occluders.Occluded(o, d, reach) != expected.has_value())
            ++wrong_any;
        if (expected)
        {
            // The same ray without its nearest triangle: the next one, or nothing.
            const uint32_t ignore[1] = {expected->triangle};
            if (occluders.Occluded(o, d, reach, ignore) != brute(o, d, reach, ignore).has_value())
                ++wrong_any;
        }
    }
    // What a solid version of the same triangles stops and this one lets through its holes.
    const Occluders solid(p, idx);
    for (int r = 0; r < 500; ++r)
    {
        const glm::vec3 o{20.0f * random() - 10.0f, 12.0f, 20.0f * random() - 10.0f}, down{0.0f, -1.0f, 0.0f};
        const auto with_holes = occluders.Closest(o, down, 30.0f), without = solid.Closest(o, down, 30.0f);
        through_holes += without && (!with_holes || with_holes->triangle != without->triangle) ? 1 : 0;
    }
    std::printf(
        "occluders: %d rays over 400 triangles, %d hit; %d nearest hits and %d any-hits differ from the test of "
        "every triangle; %d of 500 rays pass a hole a solid triangle would stop\n",
        rays, hits, wrong, wrong_any, through_holes);
    CHECK(hits > rays / 10 && wrong <= 2 && wrong_any <= 2 && through_holes > 20);
    CHECK(Occluders({}, {}).Empty() && !Occluders({}, {}).Occluded({0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 10.0f));
    // Two triangles 20 km apart, a backdrop island beside a town: no grid to cap, both are hit, nothing between.
    const std::vector<glm::vec3> far = {{0.0f, 0.0f, 0.0f},           {0.0f, 0.0f, 1.0f},
                                        {1.0f, 0.0f, 0.0f},           {20000.0f, 500.0f, 20000.0f},
                                        {20000.0f, 500.0f, 20001.0f}, {20001.0f, 500.0f, 20000.0f}};
    const std::vector<uint32_t> far_idx = {0, 1, 2, 3, 4, 5};
    const Occluders apart(far, far_idx);
    const glm::vec3 down{0.0f, -1.0f, 0.0f};
    CHECK(apart.Occluded({0.2f, 5.0f, 0.2f}, down, 10.0f) &&
          apart.Occluded({20000.2f, 505.0f, 20000.2f}, down, 10.0f) &&
          !apart.Occluded({5000.0f, 505.0f, 5000.0f}, down, 600.0f));
}

// The place's probes (fx/place_probes.hpp): one set of rays for the visibility, the near sky and the occlusion lobes.
void CheckPlaceProbes()
{
    // Outdoors: a 40 x 40 m ground; a closed hall (10 x 10 m, its ceiling 12 m up); an awning 3 m over a 6 x 6 m patch.
    std::vector<glm::vec3> p;
    std::vector<uint32_t> idx;
    AddSolid(p, idx, {-20.0f, -0.5f, -20.0f}, {20.0f, 0.0f, 20.0f});
    AddSolid(p, idx, {5.0f, 0.0f, 5.0f}, {5.3f, 12.0f, 15.0f});
    AddSolid(p, idx, {14.7f, 0.0f, 5.0f}, {15.0f, 12.0f, 15.0f});
    AddSolid(p, idx, {5.0f, 0.0f, 5.0f}, {15.0f, 12.0f, 5.3f});
    AddSolid(p, idx, {5.0f, 0.0f, 14.7f}, {15.0f, 12.0f, 15.0f});
    AddSolid(p, idx, {5.0f, 12.0f, 5.0f}, {15.0f, 12.3f, 15.0f});
    AddSolid(p, idx, {-12.0f, 3.0f, -12.0f}, {-6.0f, 3.1f, -6.0f});
    const Occluders occluders(p, idx);
    ProbeParams params;
    params.cell = 1.0f;
    params.near_sky = 10.0f;
    params.threads = 1;
    const PlaceProbes one = BakePlaceProbes(occluders, p, idx, params);
    params.threads = 4;
    const PlaceProbes four = BakePlaceProbes(occluders, p, idx, params);
    const VisibilityVolume &v = one.visibility;
    const auto open = v.Sample({-15.0f, 1.0f, 12.0f}), hall = v.Sample({10.0f, 1.5f, 10.0f}),
               awning = v.Sample({-9.0f, 1.0f, -9.0f});
    std::printf("probes: %dx%dx%d cells of %.2f m, %.2f million rays; open ground sky %.2f open %.2f, hall %.2f %.2f, "
                "awning %.2f %.2f\n",
                v.size[0], v.size[1], v.size[2], v.cell, static_cast<double>(one.rays) * 1e-6, open[0], open[1],
                hall[0], hall[1], awning[0], awning[1]);
    // The thread count does not change a byte of it.
    CHECK(!one.Empty() && v.sky_open == four.visibility.sky_open && one.near_sky == four.near_sky && one.ao.Empty());
    CHECK(one.rays == static_cast<uint64_t>(v.Cells()) * kSkyRays); // outdoors: the sky's rays only
    CHECK(open[0] > 0.9f && open[1] > 0.9f);
    CHECK(hall[0] < 0.05f && hall[1] < 0.05f); // a ceiling 12 m up closes it
    // A wall read one cell off it (as ffVisibility does) on either side: the hall's side closed, the street's open.
    const float inside_wall = v.Sample({5.3f + v.cell, 1.5f, 10.0f})[0],
                outside_wall = v.Sample({5.0f - v.cell, 1.5f, 10.0f})[0];
    std::printf("probes: by the hall's wall inside %.2f, outside %.2f\n", inside_wall, outside_wall);
    CHECK(inside_wall < 0.15f && outside_wall > 0.4f); // outside: the 12 m wall itself hides half the sky
    CHECK(awning[1] < 0.5f && awning[0] < open[0] - 0.3f);
    // The near sky (10 m): the hall's 12 m ceiling is beyond it, its walls are not; the awning closes it as the far
    // one.
    const float near_hall = SampleCells(v, one.near_sky, {10.0f, 1.5f, 10.0f}),
                near_open = SampleCells(v, one.near_sky, {-15.0f, 1.0f, 12.0f}),
                near_awning = SampleCells(v, one.near_sky, {-9.0f, 1.0f, -9.0f});
    std::printf("probes: near sky in the hall %.2f, open ground %.2f, under the awning %.2f\n", near_hall, near_open,
                near_awning);
    CHECK(near_hall > hall[0] + 0.2f && near_open > 0.9f && near_awning < near_open - 0.3f);
    CHECK(VisibilityVolume{}.Sample({0.0f, 0.0f, 0.0f})[0] == 1.0f); // none: open
    // The cells stay within the budget and a 3D texture's side.
    ProbeParams coarse = params;
    coarse.cell = 0.05f;
    coarse.max_cells = 32 * 32 * 32;
    const PlaceProbes few = BakePlaceProbes(occluders, p, idx, coarse);
    CHECK(few.visibility.Cells() <= coarse.max_cells && few.visibility.cell > 0.05f);
    CHECK(BakePlaceProbes(occluders, {}, {}, params).Empty()); // nothing to lay them over

    // An interior: a 6 x 3 x 6 m room (its walls face inwards), a table (top at 0.8 m), a barrel 0.7 m from the +x
    // wall, ceiling beams 0.4 m under the ceiling; the occlusion lobes on the room's cells.
    std::vector<glm::vec3> rp;
    std::vector<uint32_t> ridx;
    AddBox(rp, ridx, {-3.0f, 0.0f, -3.0f}, {3.0f, 3.0f, 3.0f});
    AddSolid(rp, ridx, {-0.6f, 0.76f, -0.6f}, {0.6f, 0.8f, 0.6f});
    AddSolid(rp, ridx, {1.7f, 0.0f, -0.3f}, {2.3f, 0.9f, 0.3f});
    for (float z = -2.5f; z <= 2.5f; z += 1.0f)
        AddSolid(rp, ridx, {-3.0f, 2.6f, z - 0.1f}, {3.0f, 2.8f, z + 0.1f});
    const Occluders room(rp, ridx);
    ProbeParams interior;
    interior.cell = 0.2f;
    interior.max_cells = 1u << 20;
    interior.turned = false;
    interior.ao_radius = 1.5f;
    interior.threads = 1;
    const auto started = std::chrono::steady_clock::now();
    const PlaceProbes probes = BakePlaceProbes(room, rp, ridx, interior);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    const AoVolume &volume = probes.ao;
    std::printf("probes, a room: %dx%dx%d cells of %.2f m, %.2f million rays in %.0f ms (1 thread)\n", volume.size[0],
                volume.size[1], volume.size[2], volume.cell, static_cast<double>(probes.rays) * 1e-6, ms);
    CHECK(!volume.Empty() && Near(volume.cell, 0.2f, 1e-6f) && volume.size == probes.visibility.size);
    CHECK(volume.size[0] == 32 && volume.size[1] == 17 && volume.size[2] == 32);
    // The room is closed: no sky, no sun in it.
    const auto in_room = probes.visibility.Sample({-1.5f, 1.0f, -1.5f});
    CHECK(in_room[0] < 0.02f && in_room[1] < 0.02f);
    // Receivers sample one cell off the surface along the normal (as the shader does).
    const glm::vec3 up{0.0f, 1.0f, 0.0f}, west{-1.0f, 0.0f, 0.0f};
    const float floor = volume.Sample({-1.5f, 0.2f, -1.5f}, up), under_table = volume.Sample({0.0f, 0.2f, 0.0f}, up),
                corner = volume.Sample({2.8f, 0.2f, 2.8f}, up), behind_barrel = volume.Sample({2.65f, 0.2f, 0.0f}, up),
                in_front_of_barrel = volume.Sample({1.0f, 0.2f, 0.0f}, up),
                mid_air = volume.Sample({-1.5f, 1.6f, -1.5f}, up), wall = volume.Sample({2.8f, 1.5f, -1.5f}, west),
                wall_under_beams = volume.Sample({2.8f, 2.35f, -1.5f}, west);
    std::printf(
        "probes, a room: open floor %.2f, under the table %.2f, corner %.2f, behind / in front of the barrel %.2f / "
        "%.2f, wall %.2f, wall under the beams %.2f, mid-air %.2f\n",
        floor, under_table, corner, behind_barrel, in_front_of_barrel, wall, wall_under_beams, mid_air);
    CHECK(Near(floor, kAoOpenSurface, 0.03f) && Near(wall, kAoOpenSurface, 0.03f)); // the shader's reference
    CHECK(under_table < 0.85f * floor);        // the shader scales the contrast (fx strength)
    CHECK(behind_barrel < 0.75f * floor);      // ... and behind the barrels
    CHECK(behind_barrel < in_front_of_barrel); // ... than in front of them
    CHECK(corner < 0.85f * floor);
    CHECK(wall > corner && wall < mid_air);
    CHECK(mid_air > 0.9f);
    CHECK(wall_under_beams > 0.65f * wall); // beams 0.25 m above shade a wall less than a table top shades the floor
    CHECK(volume.At({0.0f, 50.0f, 0.0f}, up) == 1.0f); // outside the grid: open
    // The winding does not matter: the same room with every triangle turned gives the same volume.
    {
        std::vector<uint32_t> turned = ridx;
        for (size_t t = 0; t + 2 < turned.size(); t += 3)
            std::swap(turned[t + 1], turned[t + 2]);
        const Occluders turned_room(rp, turned);
        interior.threads = 4;
        CHECK(BakePlaceProbes(turned_room, rp, turned, interior).ao.visibility == volume.visibility);
    }
    interior.threads = 4;
    const PlaceProbes threaded = BakePlaceProbes(room, rp, ridx, interior);
    CHECK(threaded.ao.visibility == volume.visibility && threaded.visibility.sky_open == probes.visibility.sky_open);

    // A cramped place, a corridor 1.2 m wide and 2 m high, with its walk points: its floor is as light as an open
    // floor (its baked colours hold how light the place is), a shelf across it still darkens the floor under it.
    {
        std::vector<glm::vec3> cp;
        std::vector<uint32_t> cidx;
        AddBox(cp, cidx, {-0.6f, 0.0f, -4.0f}, {0.6f, 2.0f, 4.0f});
        AddSolid(cp, cidx, {-0.6f, 0.76f, 2.0f}, {0.6f, 0.8f, 3.0f});
        ProbeParams walked = interior;
        for (float z = -3.5f; z <= 3.5f; z += 0.5f) // one walks along its middle, under the shelf too
            walked.walk.push_back({0.0f, 0.0f, z});
        const Occluders corridor_rays(cp, cidx);
        const AoVolume corridor = BakePlaceProbes(corridor_rays, cp, cidx, walked).ao;
        const float corridor_floor = corridor.Sample({0.0f, 0.2f, -1.0f}, up),
                    under_shelf = corridor.Sample({0.0f, 0.2f, 2.5f}, up);
        std::printf("probes, a corridor: floor %.2f, under the shelf %.2f\n", corridor_floor, under_shelf);
        CHECK(corridor_floor > 0.9f * kAoOpenSurface);
        CHECK(under_shelf < 0.85f * corridor_floor);
        CHECK(PlaceKey({cp, cidx, {}, {}}, walked) != PlaceKey({cp, cidx, {}, {}}, interior)); // the walk points count

        // Its walls are thinner than a cell and open sky lies right behind them: no surface of the corridor reads it,
        // up to the joints of its floor, walls and ceiling.
        const PlaceProbes closed_place = BakePlaceProbes(corridor_rays, cp, cidx, walked);
        float leaked = 0.0f;
        for (float z = -3.95f; z <= 3.96f; z += 0.1f)
            for (float along = 0.0f; along <= 1.0f; along += 0.05f)
                for (const glm::vec3 &at : {glm::vec3{-0.599f + 1.198f * along, 0.2f, z}, // the floor
                                            glm::vec3{-0.599f + 1.198f * along, 1.8f, z}, // the ceiling
                                            glm::vec3{0.4f, 0.001f + 1.998f * along, z}}) // a wall
                    leaked = std::max(leaked, closed_place.visibility.Sample(at)[1]);
        std::printf("probes, a corridor: the sun reaches its surfaces by %.2f\n", leaked);
        CHECK(leaked == 0.0f);
        // A doorway in its end wall lets the outside in: the floor by it stays open, the far end closed.
        std::vector<uint32_t> doored;
        for (size_t t = 0; t < cidx.size(); t += 3)
            if (cp[cidx[t]].z > -3.99f || cp[cidx[t + 1]].z > -3.99f || cp[cidx[t + 2]].z > -3.99f)
                doored.insert(doored.end(), {cidx[t], cidx[t + 1], cidx[t + 2]});
        const VisibilityVolume lit = BakePlaceProbes(Occluders(cp, doored), cp, doored, walked).visibility;
        std::printf("probes, a corridor with an open end: by it %.2f, at the far end %.2f\n",
                    lit.Sample({0.0f, 0.2f, -3.7f})[1], lit.Sample({0.0f, 0.2f, 3.7f})[1]);
        CHECK(lit.Sample({0.0f, 0.2f, -3.7f})[1] > 0.1f);
        CHECK(lit.Sample({0.0f, 0.2f, 3.7f})[1] < 0.05f);
    }

    // A street on a town's coarse grid (1.43 m cells): an arch 4 m over the street on its piers and a house wall. The
    // reach grows to kAoRadiusCells cells towards what stands above and beside, so the arch shades the street under it;
    // below, the ground counts only within ao_radius, as in a room, so a figure standing on open ground reads open.
    {
        std::vector<glm::vec3> sp;
        std::vector<uint32_t> sidx;
        AddSolid(sp, sidx, {-30.0f, -0.5f, -30.0f}, {30.0f, 0.0f, 30.0f});
        AddSolid(sp, sidx, {2.0f, 0.0f, -12.0f}, {3.0f, 8.0f, 12.0f});
        AddSolid(sp, sidx, {-12.0f, 0.0f, 6.0f}, {-8.0f, 4.0f, 9.0f}); // its piers, the passage 4 m wide
        AddSolid(sp, sidx, {-4.0f, 0.0f, 6.0f}, {0.0f, 4.0f, 9.0f});
        AddSolid(sp, sidx, {-12.0f, 4.0f, 6.0f}, {0.0f, 6.0f, 9.0f});
        ProbeParams street;
        street.cell = 1.43f;
        street.max_cells = 1u << 20;
        street.turned = false;
        street.ao_radius = 1.5f;
        street.lo = {-16.0f, -1.0f, -14.0f};
        street.hi = {8.0f, 10.0f, 14.0f};
        const AoVolume town = BakePlaceProbes(Occluders(sp, sidx), sp, sidx, street).ao;
        const glm::vec3 side{0.0f, 0.0f, 1.0f};
        const auto seen = [&](glm::vec3 at, glm::vec3 n) {
            return town.Sample(at + n * town.cell, n) / kAoOpenSurface;
        };
        const float open_figure = seen({-6.0f, 1.5f, -6.0f}, side), open_ground = seen({-6.0f, 0.0f, -6.0f}, up),
                    under_arch = seen({-6.0f, 0.9f, 7.5f}, side),
                    by_wall = seen({1.0f, 1.5f, -6.0f}, {1.0f, 0.0f, 0.0f});
        std::printf("probes, a town street: a figure in the open %.2f, the open ground %.2f, under the arch %.2f, "
                    "facing the wall 1 m off %.2f\n",
                    open_figure, open_ground, under_arch, by_wall);
        CHECK(open_figure > 0.95f && open_ground > 0.95f);
        CHECK(under_arch < 0.85f && by_wall < 0.7f);
        // The lobes are stacked over the visibility along y on the GPU: that side takes at most half the largest.
        ProbeParams tall = street;
        tall.cell = 0.05f;
        tall.max_cells = 1u << 24;
        tall.lo = {-1.0f, -1.0f, -1.0f};
        tall.hi = {1.0f, 9.0f, 1.0f};
        CHECK(BakePlaceProbes(Occluders(sp, sidx), sp, sidx, tall).ao.size[1] <= kProbeMaxSide / 2);
        // The visibility (the rain, the sun's reach, the sky light) is the same whether or not the lobes are baked,
        // on a turned outdoor grid too: the lobes' rays do not stand in for the sky's.
        for (const bool turned : {false, true})
        {
            ProbeParams with = street, without = street;
            with.turned = without.turned = turned;
            without.ao_radius = 0.0f;
            const PlaceProbes a = BakePlaceProbes(Occluders(sp, sidx), sp, sidx, with),
                              b = BakePlaceProbes(Occluders(sp, sidx), sp, sidx, without);
            CHECK(!a.ao.Empty());
            CHECK(a.visibility.sky_open == b.visibility.sky_open);
        }
    }

    // Under a grating (its bars and holes 25 cm, cut by its texture's alpha) against under a solid plate of the same
    // size, 0.6 m above a floor: the floor under the grating sees clearly more than under the plate, and less than an
    // open floor. The rays pass the holes themselves: no pieces, no cell size between them and the grating.
    {
        const int n = 64;
        AlphaMask checker;
        checker.width = checker.height = n;
        checker.alpha.resize(static_cast<size_t>(n) * n);
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
                checker.alpha[static_cast<size_t>(y) * n + x] = ((x / 8 + y / 8) & 1) ? 0 : 255;
        const auto mask = std::make_shared<const AlphaMask>(checker);
        const auto floor_visibility = [&](bool plate, bool grating) {
            std::vector<glm::vec3> gp;
            std::vector<uint32_t> gidx;
            AddSolid(gp, gidx, {-4.0f, -0.1f, -4.0f}, {6.0f, 0.0f, 6.0f});
            if (plate)
                AddSolid(gp, gidx, {0.0f, 0.6f, 0.0f}, {2.0f, 0.62f, 2.0f});
            std::vector<std::array<float, 2>> guv(gp.size(), std::array<float, 2>{0.0f, 0.0f});
            std::vector<Occluders::Cut> gcut(gidx.size() / 3);
            if (grating)
            {
                const auto base = static_cast<uint32_t>(gp.size());
                gp.insert(gp.end(), {glm::vec3{0.0f, 0.6f, 0.0f}, glm::vec3{2.0f, 0.6f, 0.0f},
                                     glm::vec3{2.0f, 0.6f, 2.0f}, glm::vec3{0.0f, 0.6f, 2.0f}});
                guv.insert(guv.end(), {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}});
                gidx.insert(gidx.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
                gcut.insert(gcut.end(), 2, Occluders::Cut{mask, 160.0f / 255.0f});
            }
            const Occluders rays(gp, gidx, guv, gcut);
            ProbeParams over = interior;
            over.lo = {-2.0f, -0.1f, -2.0f};
            over.hi = {4.0f, 2.0f, 4.0f};
            return BakePlaceProbes(rays, gp, gidx, over).ao.Sample({1.0f, 0.2f, 1.0f}, {0.0f, 1.0f, 0.0f});
        };
        const float open_floor = floor_visibility(false, false), under_plate = floor_visibility(true, false),
                    under_grating = floor_visibility(false, true);
        std::printf("probes, cut-out: the floor open %.2f, under a grating %.2f, under a plate %.2f\n", open_floor,
                    under_grating, under_plate);
        CHECK(under_plate < open_floor - 0.15f && under_grating > under_plate + 0.05f &&
              under_grating < open_floor - 0.05f);
    }
}

// The contact occlusion (fx/contact_occlusion.hpp): two crates of a metre side by side and a wall on a town's ground,
// in cells far larger than a crate.
void CheckContactOcclusion()
{
    std::vector<glm::vec3> p;
    std::vector<uint32_t> idx;
    AddSolid(p, idx, {-30.0f, -0.5f, -30.0f}, {30.0f, 0.0f, 30.0f});
    AddSolid(p, idx, {0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f});
    AddSolid(p, idx, {1.2f, 0.0f, 0.0f}, {2.2f, 1.0f, 1.0f});
    AddSolid(p, idx, {-8.0f, 0.0f, -6.0f}, {8.0f, 6.0f, -5.5f});
    const Occluders occluders(p, idx);
    ProbeParams params;
    params.cell = 1.43f;
    params.max_cells = 1u << 20;
    params.ao_radius = 1.5f;
    params.threads = 4;
    CHECK(BakePlaceProbes(occluders, p, idx, params).contact.Empty()); // no ground: no such place
    params.ground = {{-20, 0, -20}, {20, 0, -20}, {20, 0, 20}, {-20, 0, -20}, {20, 0, 20}, {-20, 0, 20}};
    const PlaceProbes probes = BakePlaceProbes(occluders, p, idx, params);
    const ContactOcclusion &contact = probes.contact;
    const glm::vec3 up{0, 1, 0};
    const auto light = [&](glm::vec3 at, glm::vec3 n) { return contact.Light(probes.visibility, at, n); };
    const float foot = light({0.5f, 0.0f, 1.15f}, up), away = light({0.5f, 0.0f, 2.3f}, up),
                side = light({0.5f, 0.1f, 1.0f}, {0, 0, 1}), side_top = light({0.5f, 0.95f, 1.0f}, {0, 0, 1}),
                between = light({1.0f, 0.3f, 0.5f}, {1, 0, 0}), wall_foot = light({-4.0f, 0.1f, -5.5f}, {0, 0, 1}),
                wall = light({-4.0f, 2.0f, -5.5f}, {0, 0, 1});
    std::printf(
        "contact: %zu bricks of %zu cells, a step %.2f m; the ground at a crate %.2f, 1.3 m off %.2f; the crate's "
        "side at the ground %.2f, its top %.2f, between two crates %.2f; a wall's foot %.2f, 2 m up %.2f\n",
        contact.Bricks(), probes.visibility.Cells(), probes.visibility.cell / contact.side, foot, away, side, side_top,
        between, wall_foot, wall);
    CHECK(foot < 0.7f && side < 0.7f && wall_foot < 0.7f && between < 0.7f);
    CHECK(away == 1.0f && side_top > 0.9f && wall == 1.0f);
    // The open ground stays as it was wherever its cells' samples stand against it, and only the cells where things
    // meet have samples.
    for (float x = 10.0f; x < 12.0f; x += 0.13f)
        CHECK(light({x, 0.0f, 10.0f + 0.7f * x}, up) == 1.0f);
    CHECK(contact.Bricks() > 0 && contact.Bricks() < probes.visibility.Cells() / 10);
    std::string error;
    const std::optional<PlaceProbes> back = DecodeProbes(EncodeProbes(probes), error);
    CHECK(back && back->contact.side == contact.side && back->contact.own == contact.own &&
          back->contact.brick == contact.brick && back->contact.lobes == contact.lobes);

    // A slope in the open is no darker than a floor: a surface's own plane is told from what stands on it.
    for (const float degrees : {20.0f, 45.0f, 70.0f})
        for (const float turn : {0.0f, 0.8f, 2.4f, 3.9f})
        {
            const float s = std::sin(glm::radians(degrees)), c = std::cos(glm::radians(degrees));
            const glm::vec3 normal{s * std::cos(turn), c, s * std::sin(turn)};
            const glm::vec3 a = glm::normalize(glm::cross(normal, glm::vec3(0.3f, 0.1f, 1.0f))),
                            b = glm::cross(normal, a);
            std::vector<glm::vec3> q{a * -9.0f - b * 9.0f, a * 9.0f - b * 9.0f, a * 9.0f + b * 9.0f,
                                     a * -9.0f + b * 9.0f};
            std::vector<uint32_t> qi{0, 1, 2, 0, 2, 3};
            // A post on it, so its middle has samples.
            AddSolid(q, qi, {0.8f, -1.0f, -0.1f}, {1.0f, 1.0f, 0.1f});
            params.ground = {q[0], q[1], q[2], q[0], q[2], q[3]};
            const PlaceProbes slope = BakePlaceProbes(Occluders(q, qi), q, qi, params);
            float least = 1.0f;
            for (float along = -6.0f; along < -2.0f; along += 0.37f)
                least = std::min(least, slope.contact.Light(slope.visibility, a * along, normal));
            CHECK(least > 0.93f);
        }
}

// The place's cache: one key, one file (fx/place_probes.hpp PlaceKey, PlaceFile).
void CheckPlaceCache()
{
    std::vector<glm::vec3> p;
    std::vector<uint32_t> idx;
    AddSolid(p, idx, {-4.0f, -0.1f, -4.0f}, {4.0f, 0.0f, 4.0f});
    AddSolid(p, idx, {0.0f, 1.0f, 0.0f}, {2.0f, 1.1f, 2.0f});
    std::vector<std::array<float, 2>> uv(p.size(), std::array<float, 2>{0.25f, 0.25f});
    AlphaMask leaves;
    leaves.width = leaves.height = 8;
    leaves.alpha.assign(64, 255);
    leaves.alpha[9] = 0;
    const auto mask = std::make_shared<const AlphaMask>(leaves);
    std::vector<Occluders::Cut> cut(idx.size() / 3);
    for (size_t t = 12; t < cut.size(); ++t)
        cut[t] = {mask, 0.5f};
    ProbeParams params;
    params.threads = 1;
    const uint64_t key = PlaceKey({p, idx, uv, cut}, params);
    // The same place again: the same key, whatever the threads, whichever copy of the same mask.
    ProbeParams threads = params;
    threads.threads = 7;
    const auto same_mask = std::make_shared<const AlphaMask>(leaves);
    std::vector<Occluders::Cut> same_cut = cut;
    for (size_t t = 12; t < same_cut.size(); ++t)
        same_cut[t].mask = same_mask;
    CHECK(key == PlaceKey({p, idx, uv, cut}, threads) && key == PlaceKey({p, idx, uv, same_cut}, params));
    // The geometry: a vertex a centimetre off, another index.
    std::vector<glm::vec3> moved = p;
    moved[3][1] += 0.01f;
    std::vector<uint32_t> turned = idx;
    std::swap(turned[0], turned[1]);
    CHECK(key != PlaceKey({moved, idx, uv, cut}, params) && key != PlaceKey({p, turned, uv, cut}, params));
    // The alpha: one texel of a mask, the reference of the material, where the mask lies on a cut triangle, which
    // triangles are cut at all. Each changes what a ray passes: another key.
    AlphaMask torn = leaves;
    torn.alpha[20] = 0;
    const auto torn_mask = std::make_shared<const AlphaMask>(torn);
    std::vector<Occluders::Cut> torn_cut = cut, sharper = cut, fewer = cut;
    for (size_t t = 12; t < cut.size(); ++t)
    {
        torn_cut[t].mask = torn_mask;
        sharper[t].reference = 0.75f;
    }
    fewer[12] = {};
    std::vector<std::array<float, 2>> shifted = uv;
    shifted[idx[3 * 12]][0] += 0.125f;
    CHECK(key != PlaceKey({p, idx, uv, torn_cut}, params) && key != PlaceKey({p, idx, uv, sharper}, params) &&
          key != PlaceKey({p, idx, uv, fewer}, params) && key != PlaceKey({p, idx, shifted, cut}, params) &&
          key != PlaceKey({p, idx, uv, {}}, params));
    // What changes no ray changes no key: the texture coordinates of a solid triangle (a texture moved or swapped on
    // it, its colours: the key does not see them at all).
    std::vector<std::array<float, 2>> repainted = uv;
    repainted[idx[0]] = {0.9f, 0.1f};
    CHECK(key == PlaceKey({p, idx, repainted, cut}, params));
    // The grid and what the probes hold.
    ProbeParams finer = params, near = params, lobes = params, boxed = params;
    finer.cell = 0.25f;
    near.near_sky = 10.0f;
    lobes.ao_radius = 1.5f;
    boxed.lo = {-1.0f, -1.0f, -1.0f};
    boxed.hi = {1.0f, 1.0f, 1.0f};
    for (const ProbeParams &other : {finer, near, lobes, boxed})
        CHECK(key != PlaceKey({p, idx, uv, cut}, other));

    // The probes' section: back as baked; a cut or foreign section is refused.
    const Occluders occluders(p, idx, uv, cut);
    lobes.near_sky = 5.0f;
    lobes.turned = false;
    const PlaceProbes probes = BakePlaceProbes(occluders, p, idx, lobes);
    const std::vector<uint8_t> bytes = EncodeProbes(probes);
    std::string error;
    const std::optional<PlaceProbes> back = DecodeProbes(bytes, error);
    CHECK(back && back->visibility.sky_open == probes.visibility.sky_open &&
          back->visibility.size == probes.visibility.size && back->visibility.origin == probes.visibility.origin &&
          back->visibility.cell == probes.visibility.cell && back->near_sky == probes.near_sky &&
          back->ao.visibility == probes.ao.visibility && back->ao.size == probes.ao.size && back->rays == probes.rays);
    CHECK(!DecodeProbes(std::span(bytes).first(bytes.size() - 1), error) && !error.empty());
    CHECK(!DecodeProbes(std::span(bytes).first(10), error) && !error.empty());
    std::vector<uint8_t> foreign = bytes;
    foreign[0] ^= 0xff;
    CHECK(!DecodeProbes(foreign, error) && !error.empty());

    // The file: sections by kind and key; of a kind the last `keep` stay; another place's file is refused.
    PlaceFile file;
    file.Put(PlaceSection::Probes, key, bytes);
    for (uint64_t set = 1; set <= 4; ++set)
        file.Put(PlaceSection::LightmapSet, set, std::vector<uint8_t>(set, static_cast<uint8_t>(set)), 3);
    file.Put(PlaceSection::LightmapSet, 2, {9, 9}, 3); // written again: it is the newest now
    file.Put(PlaceSection::LightmapSet, 5, {5}, 3);
    const std::vector<uint8_t> encoded = file.Encode(key);
    const std::optional<PlaceFile> read = PlaceFile::Decode(encoded, key, error);
    CHECK(read.has_value());
    if (read)
    {
        const std::span<const uint8_t> kept = read->Find(PlaceSection::Probes, key);
        CHECK(std::equal(kept.begin(), kept.end(), bytes.begin(), bytes.end()));
        CHECK(read->Find(PlaceSection::LightmapSet, 1).empty() && read->Find(PlaceSection::LightmapSet, 3).empty());
        CHECK(read->Find(PlaceSection::LightmapSet, 4).size() == 4 &&
              read->Find(PlaceSection::LightmapSet, 5).size() == 1);
        const std::span<const uint8_t> again = read->Find(PlaceSection::LightmapSet, 2);
        CHECK(again.size() == 2 && again[0] == 9);
        CHECK(read->Find(PlaceSection::Probes, key + 1).empty());
    }
    CHECK(!PlaceFile::Decode(encoded, key + 1, error) && error.find("another place") != std::string::npos);
    CHECK(!PlaceFile::Decode(std::span(encoded).first(encoded.size() - 3), key, error) && !error.empty());
    CHECK(!PlaceFile::Decode(std::span(encoded).first(6), key, error) && !error.empty());
}

// The place's bakes go before the background ones (fx/bakes.hpp BakePriority).
void CheckBakePriority()
{
    // A long background bake (a far LOD) is running, piece by piece. A bake of the place posted now starts on its own
    // lane before the background bake ends (its million pieces of a millisecond cannot end in a run: one queued
    // behind it would hang), and while it is queued or runs the background bake
    // takes no further piece. The start's time is printed, not bounded.
    std::atomic<int> pieces{0};
    std::atomic<bool> place_running{false}, place_done{false}, release{false}, background_done{false},
        background_running_at_start{false};
    std::atomic<int> pieces_at_start{-1}, pieces_while_place{-1};
    BakeTicket background = PostBake(
        "check: background",
        [&] {
            ParallelRanges(
                1000000, 1,
                [&](size_t, size_t) {
                    ++pieces;
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                },
                1);
            background_done = true;
        },
        BakePriority::Background);
    CHECK(WaitFor([&] { return pieces.load() >= 3; }));
    const auto posted = std::chrono::steady_clock::now();
    BakeTicket place = PostBake("check: place", [&] {
        background_running_at_start = !background_done.load();
        place_running = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(60)); // the piece the background bake was in ends
        pieces_at_start = pieces.load();
        while (!release)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        pieces_while_place = pieces.load();
        place_done = true;
    });
    CHECK(WaitFor([&] { return place_running.load(); }));
    const double started_ms = MsSince(posted);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    release = true;
    CHECK(WaitFor([&] { return place_done.load(); }));
    const int after_place = pieces.load();
    CHECK(WaitFor([&] { return pieces.load() > after_place + 3; })); // the background bake goes on
    std::printf("bake priority: behind a running background bake a bake of the place started after %.1f ms; the "
                "background bake took %d pieces while it ran, and went on after it\n",
                started_ms, pieces_while_place.load() - pieces_at_start.load());
    CHECK(background_running_at_start.load() && pieces_while_place.load() == pieces_at_start.load());
    background.reset();
    ShutdownBakes();
}

// The bakes' threads by budget and by the device's cores (fx/bakes.hpp BakeCoresFor, CurrentBakeBudget).
void CheckBakeBudget()
{
    // A phone with two prime cores, three big and three small ones (cpu_capacity): behind a loading picture no cap
    // of its own (the shared admission's permits decide); in play two, on the cores below the prime ones.
    const std::vector<unsigned> phone = {1024, 1024, 900, 900, 900, 400, 400, 400};
    const BakeCores loading = BakeCoresFor(BakeBudget::Loading, phone, 8),
                    play = BakeCoresFor(BakeBudget::Play, phone, 8);
    CHECK(loading.threads == 8 && loading.allowed.empty());
    CHECK(play.threads == 2 && play.allowed == std::vector<unsigned>({2, 3, 4, 5, 6, 7}));
    // One fast core and one slower: one thread in play, on the slower.
    const std::vector<unsigned> two = {1024, 512};
    CHECK(BakeCoresFor(BakeBudget::Play, two, 2).threads == 1 &&
          BakeCoresFor(BakeBudget::Play, two, 2).allowed == std::vector<unsigned>({1}));
    // No capacities (a desktop), or all the same: no core is told from another; two threads in play all the same.
    const BakeCores desktop = BakeCoresFor(BakeBudget::Play, {}, 16);
    const std::vector<unsigned> even(4, 1024);
    CHECK(desktop.threads == 2 && desktop.allowed.empty());
    CHECK(BakeCoresFor(BakeBudget::Play, even, 4).threads == 2 &&
          BakeCoresFor(BakeBudget::Play, even, 4).allowed.empty());
    CHECK(BakeCoresFor(BakeBudget::Play, {}, 1).threads == 1);

    // The budget follows the shared admission: Loading in its opaque phase (a loading picture covers the scene),
    // Play otherwise. In play a bake's pieces run on no more than kPlayBakeThreads threads, whatever it asks for; when
    // the loading picture goes while it runs, the threads beyond the budget wait at their next piece.
    CpuAdmission &admission = SharedCpuAdmission();
    const uint64_t generation = 77;
    // Counted, not timed: a thread is "late" on its second piece begun after the picture went, which proves it asked
    // the budget again since (its first may be the one it had already taken). With four cores or more the shrinking
    // bake first waits until more than kPlayBakeThreads threads run pieces, then lets the picture go.
    const bool wide = std::thread::hardware_concurrency() >= 4;
    const auto threads_of = [&](unsigned asked, bool shrink) {
        std::mutex mutex;
        std::condition_variable wider;
        std::set<std::thread::id> seen, late;
        std::map<std::thread::id, int> after;
        bool gone = false;
        ParallelRanges(
            4000, asked,
            [&](size_t, size_t) {
                {
                    std::unique_lock lock(mutex);
                    const auto id = std::this_thread::get_id();
                    seen.insert(id);
                    if (gone && ++after[id] >= 2)
                        late.insert(id);
                    if (shrink && !gone)
                    {
                        wider.notify_all();
                        if (wide)
                            wider.wait(lock, [&] { return gone || seen.size() > kPlayBakeThreads; });
                        if (!gone)
                        {
                            admission.end(generation);
                            gone = true;
                            wider.notify_all();
                        }
                    }
                }
                std::this_thread::sleep_for(std::chrono::microseconds(300)); // pieces long enough for helpers to join
            },
            10);
        return std::pair<size_t, size_t>(seen.size(), late.size());
    };
    admission.end(generation);
    CHECK(CurrentBakeBudget() == BakeBudget::Play);
    const auto in_play = threads_of(8, false);
    admission.begin(generation, true);
    admission.opaque(generation, true);
    CHECK(CurrentBakeBudget() == BakeBudget::Loading);
    const auto shrunk = threads_of(8, true);
    CHECK(CurrentBakeBudget() == BakeBudget::Play);
    std::printf(
        "bake budget: in play %u threads; a bake asking for 8 ran on %zu in play; one that began on %zu behind a "
        "loading picture ended on %zu after it went\n",
        kPlayBakeThreads, in_play.first, shrunk.first, shrunk.second);
    CHECK(in_play.first <= kPlayBakeThreads && shrunk.second <= kPlayBakeThreads && shrunk.second >= 1);
    CHECK(!wide || shrunk.first > kPlayBakeThreads); // it did start wider
}

// Gloss maps (gloss_map.hpp): the class table on TEHO's names, the class order on one texture, the texel cues.
void CheckGlossMaps()
{
    const auto gloss = [](const char *path) { return ClassifyGlossName(NormalizeTexturePath(path)).gloss; };
    CHECK(gloss("Resource\\Textures\\cannon_T1.tga.tx") == GlossClass::Metal);
    CHECK(gloss("Resource\\Textures\\dm_guns.tga.tx") == GlossClass::Metal);
    CHECK(gloss("Resource\\Textures\\Gundeck_1.tga.tx") == GlossClass::DryWood);
    CHECK(gloss("Resource\\Textures\\Ships\\Brig1\\Hull1\\brighull1.tga.tx") == GlossClass::PaintedWood);
    CHECK(gloss("Resource\\Textures\\Ships\\Brig1\\Hull1\\deck_brig.tga.tx") == GlossClass::DryWood);
    CHECK(gloss("Resource\\Textures\\Ships\\parus_common.tga.tx") == GlossClass::Matte);
    CHECK(gloss("Resource\\Textures\\GlassWindow.tga.tx") == GlossClass::Glass);
    CHECK(gloss("Resource\\Textures\\windtavern2ins.tga.tx") == GlossClass::Glass);
    CHECK(gloss("Resource\\Textures\\windmill_walls.tga.tx") == GlossClass::Building);
    CHECK(gloss("Resource\\Textures\\tavern2ins.tga.tx") == GlossClass::Interior);
    CHECK(gloss("Resource\\Textures\\BigHouse01.tga.tx") == GlossClass::Building);
    CHECK(gloss("Resource\\Textures\\furnitureU1.tga.tx") == GlossClass::Lacquered);
    CHECK(gloss("Resource\\Textures\\bag2.tga.tx") == GlossClass::Leather);
    CHECK(gloss("Resource\\Textures\\063pierres.tga.tx") == GlossClass::Stone);
    CHECK(gloss("Resource\\Textures\\Barn2_bump.tga.tx") == GlossClass::None);
    CHECK(gloss("Resource\\Textures\\Characters\\blaze.tga.tx") == GlossClass::Character);
    CHECK(gloss("Resource\\Textures\\antigua.tga.tx") == GlossClass::None);

    // The roughness network's output corrected (no model here: fields made up): GGX's roughness as the highlight's
    // power, the grooves of the height, dark non-metal texels, the metal mask, the class caps.
    constexpr int kSize = 64;
    constexpr size_t kTexels = size_t(kSize) * kSize;
    std::vector<uint8_t> grey, rusty;
    for (size_t i = 0; i < kTexels; ++i)
    {
        const uint8_t n = static_cast<uint8_t>((i * 7919) % 23), grain = static_cast<uint8_t>((i * 104729) % 41);
        rusty.insert(rusty.end(), {static_cast<uint8_t>(40 + grain), static_cast<uint8_t>(18 + grain / 2),
                                   static_cast<uint8_t>(6), 255});
        grey.insert(grey.end(),
                    {static_cast<uint8_t>(95 + n), static_cast<uint8_t>(100 + n), static_cast<uint8_t>(105 + n), 255});
    }
    const std::vector<float> flat(kTexels, 0.5f);
    const auto mean = [&](const GlossField &f) {
        double sum = 0.0;
        for (const float g : f.gloss)
            sum += g;
        return f.gloss.size() == kTexels ? sum / static_cast<double>(kTexels) : -1.0;
    };
    const auto at = [&](float r, GlossClass c, const std::vector<uint8_t> &rgba = {}) {
        return mean(
            GlossOfRoughness(std::vector<float>(kTexels, r), flat, rgba.empty() ? grey : rgba, kSize, kSize, c));
    };
    // r 0.3: alpha 0.09, power 2/0.0081 - 2 = 245, g = (log2 245 - 3) / 4.5 = 1.1 -> 1; r 0.5: power 30, 0.42; r 0.67
    // and up: matte.
    std::printf("gloss of roughness 0.3 %.2f, 0.5 %.2f, 0.7 %.2f\n", at(0.3f, GlossClass::Glass),
                at(0.5f, GlossClass::Glass), at(0.7f, GlossClass::Glass));
    CHECK(at(0.3f, GlossClass::Glass) > 0.99 && std::abs(at(0.5f, GlossClass::Glass) - 0.424) < 0.02 &&
          at(0.7f, GlossClass::Glass) == 0.0);
    // Caps: cloth and plaster 0.1, stone 0.35.
    CHECK(std::abs(at(0.3f, GlossClass::Matte) - 0.1) < 1e-6 && std::abs(at(0.3f, GlossClass::Stone) - 0.35) < 1e-6);
    // Dark non-metal texels lose the gloss; metal keeps it, and polished metal at least half of it whatever the
    // network.
    const std::vector<uint8_t> black(kTexels * 4, 8);
    CHECK(at(0.5f, GlossClass::Glass, black) < 0.01 && at(0.5f, GlossClass::Metal, black) > 0.4);
    const std::vector<float> mask = GlossMetalMask(grey, kSize, kSize), rust_mask = GlossMetalMask(rusty, kSize, kSize);
    std::printf("metal: grey %.2f (mask %.2f), rust %.2f (mask %.2f)\n", at(0.9f, GlossClass::Metal), mask[100],
                at(0.9f, GlossClass::Metal, rusty), rust_mask[100]);
    CHECK(at(0.9f, GlossClass::Metal) > 0.45 && at(0.9f, GlossClass::Metal, rusty) + 0.1 < at(0.9f, GlossClass::Metal));
    CHECK(mask.size() == kTexels && mask[100] > 0.95f && rust_mask[100] < 0.8f);
    CHECK(GlossOfRoughness(flat, flat, grey, kSize, kSize, GlossClass::None).gloss.empty());
    CHECK(GlossOfRoughness(flat, {}, grey, kSize, kSize, GlossClass::Stone).gloss.empty());
    // A groove in the height keeps a quarter of the gloss.
    std::vector<float> groove = flat;
    for (int y = 0; y < kSize; ++y)
        for (int x = 30; x < 33; ++x)
            groove[size_t(y) * kSize + x] = 0.1f;
    const GlossField grooved =
        GlossOfRoughness(std::vector<float>(kTexels, 0.4f), groove, grey, kSize, kSize, GlossClass::Glass);
    CHECK(grooved.gloss[31] < 0.4f * grooved.gloss[10]);
    // The gloss map file's texture: RG8, all mips, R the metal mask, G the gloss.
    const GlossField metal = GlossOfRoughness(flat, flat, grey, kSize, kSize, GlossClass::Metal);
    const NormalMap material = GlossMaterial(metal);
    CHECK(material.format == NormalMapFormat::Rg8 && material.width == kSize && material.mip_count == 7 &&
          material.rg.size() == NormalMapBytes(kSize, kSize, NormalMapFormat::Rg8) && material.rg[200] > 240 &&
          std::abs(material.rg[201] - std::lround(metal.gloss[100] * 255.0f)) <= 1);
}

// The parallax trust (parallax_trust.hpp): plain relief keeps it, a dark pane set into a wall loses it, a texture of
// nothing but panes is below the coverage a texture needs; the shipped exclusion list (parallax_exclusions.hpp).
void CheckParallaxTrust()
{
    const int n = 256;
    const size_t texels = static_cast<size_t>(n) * n;
    std::vector<uint8_t> rgba(texels * 4, 255);
    std::vector<float> height(texels);
    uint32_t seed = 12345;
    const auto noise = [&seed] {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>(seed >> 8) / 16777216.0f;
    };
    // Plain stone: mid-grey colour with grain, a height of grain with thin joints.
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
        {
            const size_t t = static_cast<size_t>(y) * n + x;
            const uint8_t grey = static_cast<uint8_t>(120 + noise() * 60.0f);
            rgba[t * 4] = rgba[t * 4 + 1] = rgba[t * 4 + 2] = grey;
            height[t] = 0.6f + noise() * 0.1f - ((x % 32 < 2 || y % 32 < 2) ? 0.3f : 0.0f);
        }
    const std::vector<float> plain = ParallaxTrust(rgba, height, n, n);
    CHECK(plain.size() == texels && TrustCoverage(plain) > 0.95f);
    // A window: a 40 x 56 texel pane, dark and flat, its height deep.
    std::vector<uint8_t> walled = rgba;
    std::vector<float> recessed = height;
    for (int y = 100; y < 156; ++y)
        for (int x = 100; x < 140; ++x)
        {
            const size_t t = static_cast<size_t>(y) * n + x;
            walled[t * 4] = walled[t * 4 + 1] = walled[t * 4 + 2] = 20;
            recessed[t] = 0.05f;
        }
    const std::vector<float> with_window = ParallaxTrust(walled, recessed, n, n);
    CHECK(with_window[128 * n + 120] < 0.05f);                                     // the pane: no parallax
    CHECK(with_window[20 * n + 20] > 0.95f && with_window[200 * n + 200] > 0.95f); // the wall far from it keeps it
    CHECK(TrustCoverage(with_window) > 0.85f && TrustCoverage(with_window) < 0.97f);
    // Nothing but dark flat glass: no trusted texel to speak of.
    std::vector<uint8_t> glass(texels * 4, 15);
    CHECK(TrustCoverage(ParallaxTrust(glass, std::vector<float>(texels, 0.5f), n, n)) < kParallaxMinCoverage);
    CHECK(ParallaxTrust(rgba, std::vector<float>(10), n, n).empty());

    // In the material: the pane's height goes to the top (1), the coverage is kept; a texture below the
    // coverage keeps its height whole.
    NormalMap map;
    map.width = map.height = n;
    map.format = NormalMapFormat::Rg8;
    for (int w = n; w >= 1; w /= 2)
        ++map.mip_count;
    map.rg.assign(NormalMapBytes(n, n), 128);
    std::vector<float> varied = recessed;
    for (size_t t = 0; t < texels; ++t)
        varied[t] += 0.3f * static_cast<float>((t / n / 8 + t % n / 8) & 1);
    CHECK(AddReliefMaterial(map, ReliefClass::Stone, varied, {}, walled));
    CHECK(map.trust_coverage > 0.85f);
    CHECK(map.material[(128 * n + 120) * 2] > 250); // the pane: the top
    const auto masked_material = map.material;
    const float coverage = map.trust_coverage;
    // An existing cache keeps the zero-displacement window mask when the upload refreshes its masonry depth.
    map.depth = 3.0f * static_cast<float>(n) / kReliefMapSize;
    RefreshReliefDepth(map, ReliefClass::Stone);
    CHECK(map.depth == 6.0f * static_cast<float>(n) / kReliefMapSize && map.material == masked_material &&
          map.trust_coverage == coverage);
    NormalMap dark = map;
    dark.material.clear();
    CHECK(AddReliefMaterial(dark, ReliefClass::Stone, varied, {}, glass));
    CHECK(dark.trust_coverage < kParallaxMinCoverage);

    // The lists.
    ParallaxExclusions lists;
    std::vector<std::string> problems;
    lists.LoadShipped("# comment\nexclude signboardsa  # a sign\n\nbad name\ninclude locations/wall\n", &problems);
    CHECK(lists.shipped_count() == 2 && problems.size() == 1);
    CHECK(lists.Of("signboardsa") == ParallaxExclusions::Verdict::Excluded &&
          lists.Of("locations/wall") == ParallaxExclusions::Verdict::Included &&
          lists.Of("tavern2") == ParallaxExclusions::Verdict::Default);
    // Masonry takes the parallax by default, nothing else does.
    CHECK(ReliefTakesParallax(ReliefClass::Stone) && ReliefTakesParallax(ReliefClass::Building) &&
          ReliefTakesParallax(ReliefClass::Character) && !ReliefTakesParallax(ReliefClass::Wood) &&
          !ReliefTakesParallax(ReliefClass::Prop) && !ReliefTakesParallax(ReliefClass::Plaster) &&
          !ReliefTakesParallax(ReliefClass::Metal) && !ReliefTakesParallax(ReliefClass::HeightMap) &&
          !ReliefTakesParallax(ReliefClass::None));
    // The gate: the list first, then the class and the trusted share (characters as masonry).
    CHECK(lists.Allows("characters/face", ReliefClass::Character, kParallaxMinCoverage));
    CHECK(!lists.Allows("characters/face", ReliefClass::Character, kParallaxMinCoverage - 0.001f));
    CHECK(lists.Allows("tavern2", ReliefClass::Stone, 1.0f) && !lists.Allows("tavern2", ReliefClass::Wood, 1.0f));
    CHECK(!lists.Allows("signboardsa", ReliefClass::Stone, 1.0f));
    CHECK(lists.Allows("locations/wall", ReliefClass::Wood, 0.0f));
    ParallaxExclusions again;
    again.LoadShipped(ParallaxExclusions::ShippedText());
    CHECK(again.shipped_count() > 0 && again.Of("pierwood1") == ParallaxExclusions::Verdict::Included);
}

void CheckUpscale()
{
    // Which textures get a ×2, and how their tiles are padded.
    CHECK(ClassifyUpscale("locations/cobblem1", ReliefClass::Stone, false) == UpscaleTarget::Surface);
    CHECK(ClassifyUpscale("locations/cobblem1", ReliefClass::Stone, true) == UpscaleTarget::None); // alpha-cut
    CHECK(ClassifyUpscale("characters/blaze", ReliefClass::None, false) == UpscaleTarget::Character);
    CHECK(ClassifyUpscale("weather/sky/sky1", ReliefClass::None, false) == UpscaleTarget::None);
    CHECK(ClassifyUpscale("bump/wallbump", ReliefClass::HeightMap, false) == UpscaleTarget::None);
    CHECK(UpscaleWraps(UpscaleTarget::Surface, ReliefClass::Stone) &&
          !UpscaleWraps(UpscaleTarget::Surface, ReliefClass::Building) &&
          !UpscaleWraps(UpscaleTarget::Character, ReliefClass::None));
    CHECK(ReliefMapsFromUpscale(512, 256) && !ReliefMapsFromUpscale(1024, 512));
    CHECK(UpscaleSize(1024, 512) && !UpscaleSize(2048, 2048) && !UpscaleSize(0, 64));
    CHECK(UpscaleMethod(false) != UpscaleMethod(true));
    // The budget from the RAM.
    CHECK(UpscaleBudgetBytes(2ull << 30) == 64ull << 20 && UpscaleBudgetBytes(8ull << 30) == 256ull << 20 &&
          UpscaleBudgetBytes(16ull << 30) == 384ull << 20);
    // Residency: nearest first within the budget; a resident one is kept until kUpscaleFar; not drawn = released.
    {
        const uint64_t mb = 1ull << 20;
        const UpscaleCandidate c[] = {{5.0f, 6 * mb, false},  {2.0f, 6 * mb, false}, {30.0f, 1 * mb, true},
                                      {30.0f, 1 * mb, false}, {-1.0f, 1 * mb, true}, {10.0f, 6 * mb, false},
                                      {40.0f, 1 * mb, true},  {20.0f, 1 * mb, false}};
        const UpscalePlan plan = PlanUpscaleResidency(c, 14 * mb);
        CHECK(plan.keep[1] && plan.keep[0] && !plan.keep[5] && plan.keep[2] && !plan.keep[3] && !plan.keep[4] &&
              !plan.keep[6] && plan.keep[7]);
        CHECK(plan.bytes == 14 * mb && plan.limited == 1 && plan.nearest_limited == 10.0f);
        CHECK(PlanUpscaleResidency(c, 64 * mb).limited == 0);
    }
    // The cache: written atomically, read back, a damaged file deleted.
    {
        const std::filesystem::path dir = std::filesystem::temp_directory_path() / "storm_fx_upscale_check";
        std::filesystem::remove_all(dir);
        std::vector<uint8_t> ktx(5000);
        for (size_t i = 0; i < ktx.size(); ++i)
            ktx[i] = static_cast<uint8_t>(i * 7);
        CHECK(!HasUpscaled(dir, 1) && WriteUpscaled(dir, 1, ktx) && HasUpscaled(dir, 1));
        const std::optional<std::vector<uint8_t>> back = ReadUpscaled(dir, 1);
        CHECK(back && *back == ktx);
        CHECK(!ReadUpscaled(dir, 2));
        {
            std::fstream f(UpscaleFile(dir, 1), std::ios::in | std::ios::out | std::ios::binary);
            f.seekp(100);
            f.put(static_cast<char>(0x5a));
        }
        std::string error;
        CHECK(!ReadUpscaled(dir, 1, &error) && !error.empty() && !HasUpscaled(dir, 1));
        std::filesystem::remove_all(dir);
    }
}

// The clouds' shadows: one place for a whole ray to the sun, the same through any camera and world origin, carried by
// the wind; and none without a broken sky and a sun well up.
void CheckCloudShade()
{
    CloudShadeInput input;
    input.sun_dir = glm::normalize(glm::vec3(0.5f, 0.7f, -0.4f));
    input.cover = 0.3f;
    const std::array<float, 16> straight{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const auto at = [](const CloudShadeRows &rows, glm::vec3 p) {
        return glm::vec2(glm::dot(rows[0], glm::vec4(p, 1.0f)), glm::dot(rows[1], glm::vec4(p, 1.0f)));
    };
    // The same place of the noise, which repeats.
    const auto same = [](glm::vec2 a, glm::vec2 b) {
        const float period = static_cast<float>(kCloudShadePeriod);
        return std::fabs(std::remainder(a.x - b.x, period)) < 1e-3f &&
               std::fabs(std::remainder(a.y - b.y, period)) < 1e-3f;
    };
    const glm::vec3 point(120.0f, 4.0f, -75.0f);
    const CloudShadeRows rows = CloudShadeUniform(input, straight, {});
    CHECK(rows[2].x > 0.3f && rows[2].x < 0.9f && rows[2].y < rows[2].z);
    CHECK(same(at(rows, point), at(rows, point + 300.0f * input.sun_dir)));
    CHECK(!same(at(rows, point), at(rows, point + glm::vec3(30.0f, 0.0f, 0.0f))));
    // A camera turned about the vertical and moved (row vectors: p R + t), its device's world 2000 m off.
    const float c = std::cos(0.7f), s = std::sin(0.7f);
    const std::array<float, 16> view{c, 0, s, 0, 0, 1, 0, 0, -s, 0, c, 0, 11.0f, -3.0f, 25.0f, 1};
    const glm::vec3 origin(2000.0f, 0.0f, -900.0f), local = point - origin;
    const glm::vec3 seen(local.x * c - local.z * s + 11.0f, local.y - 3.0f, local.x * s + local.z * c + 25.0f);
    CHECK(same(at(CloudShadeUniform(input, view, origin), seen), at(rows, point)));
    // The wind carries them: what was here is now downwind. Far on, the rows stay small.
    input.shift = {85.0, 0.0};
    CHECK(same(at(CloudShadeUniform(input, straight, {}), point + glm::vec3(85.0f, 0.0f, 0.0f)), at(rows, point)));
    input.shift = {4.0e6, -7.0e6};
    for (size_t i = 0; i < 2; ++i)
        CHECK(std::fabs(CloudShadeUniform(input, straight, {})[i].w) <= kCloudShadePeriod);
    CloudShadeInput none = input;
    none.sun_shown = 0.0f;
    CHECK(CloudShadeLook(none).x == 0.0f);
    none = input;
    none.cover = 0.0f;
    CHECK(CloudShadeLook(none).x == 0.0f);
    none.cover = 1.0f;
    CHECK(CloudShadeLook(none).x == 0.0f);
    none = input;
    none.sun_dir = glm::normalize(glm::vec3(1.0f, 0.1f, 0.0f));
    CHECK(CloudShadeLook(none).x == 0.0f);
}

int main()
{
    CheckCloudShade();
    CheckParallaxGeometry();
    CheckSettings();
    CheckLut();
    CheckToneCurve();
    CheckCameraRange();
    CheckSky();
    CheckLighting();
    CheckSupport();
    CheckCapsProfiles();
    CheckLightFalloff();
    CheckLights();
    CheckFlashes();
    CheckShadows();
    CheckNormalMaps();
    CheckCheapUpgrades();
    CheckHeightMapSizes();
    CheckReliefModel();
    CheckReliefMaterial();
    CheckReliefRules();
    CheckFixtures();
    CheckLampSight();
    CheckLampShadows();
    CheckInteriorLight();
    CheckWindowRays();
    CheckHaloShape();
    CheckCutout();
    CheckSunFit();
    CheckTownLight();
    CheckOccluders();
    CheckPlaceProbes();
    CheckContactOcclusion();
    CheckPlaceCache();
    CheckBakeThermal();
    CheckBakeCancel();
    CheckBakeLoads();
    CheckBakePriority();
    CheckBakeBudget();
    CheckParallaxTrust();
    CheckGlossMaps();
    CheckUpscale();
    if (failures)
    {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("fx core checks passed\n");
    return 0;
}
