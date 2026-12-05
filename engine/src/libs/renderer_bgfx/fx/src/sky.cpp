#include "storm/fx/sky.hpp"

#include "gpu_util.hpp"

#include "storm/fx/cloud_file.hpp"

#include "storm/render/log.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

namespace storm::fx
{
using namespace detail;

namespace
{
constexpr uint16_t kSkyUniforms = 29 + kHazeAzimuths; // u_fxSky, fs_fx_sky.sc
constexpr uint8_t kFirstCube = 3;                     // s_fxCloud*, fs_fx_sky.sc
constexpr uint8_t kFirstOldCube = 9;                  // s_fxCloudOld*, fs_fx_sky.sc
// A generated layer is made anew once it has drifted this share of its height (fs_fx_sky.sc fxDrift moves the cubes
// until then; the larger the drift, the more a cloud's parts above and below that height stray from where they
// belong), on this many threads beside the caller's (the game plays on), and the new cubes fade in over kDriftFade.
constexpr float kRemakeDrift = 0.35f;
constexpr unsigned kRemakeThreads = 2;
constexpr float kDriftFade = 6.0f; // seconds

bool Drawn(const CloudLayer &layer)
{
    return layer.positive != bgfx::kInvalidHandle && layer.negative != bgfx::kInvalidHandle;
}

// A textured layer's uniform: its turn's cosine and sine, its radiance scale (0: no layer) and its ambient response's
// scale (below 0: the mean of its six responses).
glm::vec4 LayerUniform(const CloudLayer &layer, float turn)
{
    return {std::cos(turn), std::sin(turn), Drawn(layer) ? layer.radiance_scale : 0.0f,
            layer.has_ambient ? layer.ambient_scale : -1.0f};
}

// A generated layer's means where it is opaque (its responses' measured means; the cover scales them).
CloudMeans GeneratedMeans(glm::vec3 positive, glm::vec3 negative)
{
    return {1.0f, positive, negative, glm::dot(positive + negative, glm::vec3(1.0f / 6.0f))};
}

// One cube of RGBA8 faces (cloud_cubes.hpp's order and encoding).
bgfx::TextureHandle Cube(const std::vector<uint8_t> &texels, int size)
{
    return bgfx::createTextureCube(uint16_t(size), false, 1, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_SRGB,
                                   bgfx::copy(texels.data(), uint32_t(texels.size())));
}
} // namespace

Sky::~Sky()
{
    Shutdown();
}

void Sky::Shutdown()
{
    Destroy(u_aerial_);
    Destroy(u_sky_);
    Destroy(s_sun_disc_);
    Destroy(s_moon_disc_);
    Destroy(blank_);
    for (bgfx::UniformHandle &cube : s_cubes_)
        Destroy(cube);
    if (next_.valid())
        next_.wait();
    next_ = {};
    for (bgfx::UniformHandle &cube : s_old_cubes_)
        Destroy(cube);
    for (bgfx::TextureHandle &cube : old_cubes_)
        Destroy(cube);
    for (bgfx::TextureHandle &cube : generated_cubes_)
        Destroy(cube);
    for (bgfx::TextureHandle &cube : file_cubes_)
        Destroy(cube);
    generated_ = {};
    files_ = {};
    Destroy(program_);
    resources_ = false;
}

void Sky::Update(const WeatherInput &weather, float camera_height)
{
    camera_height_ = camera_height;
    // The drawn sky takes the weather of every frame; its light and colours are computed anew only when the clock or
    // the weather moved them by a visible step (SkyStill).
    weather_ = weather;
    if (state_valid_ && SkyStill(computed_, weather))
        return;
    computed_ = weather;
    state_ = ComputeSky(weather, Layers());
    state_valid_ = true;
}

void Sky::SetDiscs(uint16_t sun, uint16_t moon)
{
    sun_disc_.idx = sun;
    moon_disc_.idx = moon;
}

void Sky::SetCloudLayers(const CloudLayers &layers)
{
    clouds_ = layers;
    state_valid_ = false;
    EnsureGenerated();
}

void Sky::SetCloudFiles(const std::array<std::filesystem::path, 3> &files)
{
    if (files != files_)
    {
        files_ = files;
        for (bgfx::TextureHandle &cube : file_cubes_)
            Destroy(cube);
        file_layers_ = {};
        file_layers_.ambient_strength = kGeneratedCloudAmbient;
        const std::array<CloudLayer *, 3> layers = {&file_layers_.base, &file_layers_.upper, &file_layers_.rain};
        for (size_t i = 0; i < files.size(); ++i)
        {
            if (files[i].empty())
                continue;
            const auto started = std::chrono::steady_clock::now();
            std::string error;
            const std::optional<CloudFile> file = ReadCloudFile(files[i], kCloudFileFace, error);
            if (!file)
            {
                render::Log().error("fx: the cloud file {} is not read ({}): its layer is not drawn", files[i].string(),
                                    error);
                continue;
            }
            file_cubes_[2 * i] = Cube(file->cube.a, file->cube.size);
            file_cubes_[2 * i + 1] = Cube(file->cube.b, file->cube.size);
            *layers[i] = {file_cubes_[2 * i].idx, file_cubes_[2 * i + 1].idx, file->cube.radiance_scale,
                          file->ambient_scale, file->has_ambient};
            layers[i]->means = MeasureCloudMeans(file->cube, file->ambient_scale, file->has_ambient);
            render::Log().info(
                "fx: sky clouds from {} ({} texels a face) in {:.0f} ms; over the sky above {:.2f} opaque",
                files[i].filename().string(), file->cube.size,
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count(),
                layers[i]->means.opacity);
        }
    }
    SetCloudLayers(file_layers_);
}

bool Sky::Textured() const
{
    return Drawn(clouds_.base);
}

CloudLayers Sky::Layers() const
{
    if (!Textured())
        return generated_;
    CloudLayers layers = clouds_;
    layers.from_files = true;
    if (!Drawn(layers.rain))
        layers.rain = generated_.rain;
    return layers;
}

void Sky::EnsureGenerated()
{
    // The base and upper layers for a game without its own, by its seed; the rain layer for one without its own.
    const bool base = !Textured() && (!bgfx::isValid(generated_cubes_[0]) || generated_.seed != clouds_.seed);
    const bool rain = (!Textured() || !Drawn(clouds_.rain)) && !bgfx::isValid(generated_cubes_[4]);
    if (!base && !rain)
        return;
    const auto started = std::chrono::steady_clock::now();
    // It runs while a place loads, behind its loading picture: every core takes part (fx::CpuAdmission's rule there).
    KeepGenerated(
        GenerateClouds(base, clouds_.seed, weather_.cloud_shift, std::max(std::thread::hardware_concurrency(), 1u) - 1),
        base, rain);
    if (base)
        made_shift_ = weather_.cloud_shift;
    // The scene's fill does not light the generated layers: the clear sky does (SkyState::cloud_light).
    generated_.ambient_strength = 0.0f;
    state_valid_ = false;
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    if (base)
        render::Log().info("fx: sky clouds made in {:.0f} ms (base and upper layers of seed {}{})", ms, clouds_.seed,
                           rain ? ", rain layer" : "");
    else
        render::Log().info("fx: sky clouds made in {:.0f} ms (the rain layer: the game's clouds have none)", ms);
}

void Sky::KeepGenerated(const GeneratedClouds &made, bool base, bool rain)
{
    // A layer's cubes at `first` of generated_cubes_.
    const auto keep = [&](const CloudCube &cube, size_t first, glm::vec3 positive, glm::vec3 negative,
                          CloudLayer &layer) {
        Destroy(generated_cubes_[first]);
        Destroy(generated_cubes_[first + 1]);
        generated_cubes_[first] = Cube(cube.a, cube.size);
        generated_cubes_[first + 1] = Cube(cube.b, cube.size);
        layer = {generated_cubes_[first].idx, generated_cubes_[first + 1].idx, cube.radiance_scale, 0.0f, false};
        layer.means = GeneratedMeans(positive, negative);
        layer.generated = true;
    };
    if (base)
    {
        keep(made.base, 0, kCumulusPositive, kCumulusNegative, generated_.base);
        keep(made.upper, 2, kCumulusPositive, kCumulusNegative, generated_.upper);
        generated_.upper.cover_share = kUpperCoverShare;
        base_cut_ = made.base_cut;
        upper_cut_ = made.upper_cut;
        generated_.seed = clouds_.seed;
    }
    if (rain)
        keep(made.rain, 4, kRainPositive, kRainNegative, generated_.rain);
}

void Sky::FollowDrift()
{
    if (Textured() || !bgfx::isValid(generated_cubes_[0]))
        return;
    if (next_.valid())
    {
        if (next_.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        const auto started = std::chrono::steady_clock::now();
        GeneratedClouds made = next_.get();
        // Made for a sky the place has since replaced (another seed): dropped.
        if (next_seed_ != generated_.seed)
            return;
        // The cubes shown so far stay for the cross-fade, with the terms they are drawn with.
        old_generated_ = generated_;
        old_base_cut_ = base_cut_;
        old_upper_cut_ = upper_cut_;
        for (size_t i = 0; i < old_cubes_.size(); ++i)
        {
            Destroy(old_cubes_[i]);
            old_cubes_[i] = generated_cubes_[i];
            generated_cubes_[i] = BGFX_INVALID_HANDLE;
        }
        old_shift_ = made_shift_;
        KeepGenerated(made, true, true);
        made_shift_ = next_shift_;
        fade_begun_ = started;
        state_valid_ = false;
        const auto ms = [](auto from, auto to) { return std::chrono::duration<double, std::milli>(to - from).count(); };
        render::Log().info("fx: sky clouds moved with the wind, made anew for {:.0f} m of drift in {:.0f} ms on {} "
                           "threads, taken in {:.1f} ms",
                           glm::length(next_shift_[1] - old_shift_[1]), ms(next_begun_, started), kRemakeThreads,
                           ms(started, std::chrono::steady_clock::now()));
        return;
    }
    float farthest = 0.0f;
    for (size_t i = 0; i < made_shift_.size(); ++i)
        farthest = std::max(farthest, glm::length(weather_.cloud_shift[i] - made_shift_[i]) / kDriftHeight[i]);
    if (farthest < kRemakeDrift)
        return;
    next_seed_ = generated_.seed;
    next_shift_ = weather_.cloud_shift;
    next_begun_ = std::chrono::steady_clock::now();
    next_ = std::async(std::launch::async, [seed = next_seed_, shift = next_shift_] {
        return GenerateClouds(true, seed, shift, kRemakeThreads);
    });
}

void Sky::EnsureResources()
{
    if (resources_)
        return;
    resources_ = true;
    u_aerial_ = bgfx::createUniform("u_fxAerial", bgfx::UniformType::Vec4, 3);
    u_sky_ = bgfx::createUniform("u_fxSky", bgfx::UniformType::Vec4, kSkyUniforms);
    s_sun_disc_ = bgfx::createUniform("s_fxSunDisc", bgfx::UniformType::Sampler);
    s_moon_disc_ = bgfx::createUniform("s_fxMoonDisc", bgfx::UniformType::Sampler);
    program_ = LoadProgram("vs_fx_sky", "fs_fx_sky");
    static constexpr std::array<const char *, 6> kCubes = {"s_fxCloudBaseA",  "s_fxCloudBaseB", "s_fxCloudUpperA",
                                                           "s_fxCloudUpperB", "s_fxCloudRainA", "s_fxCloudRainB"};
    for (size_t i = 0; i < kCubes.size(); ++i)
        s_cubes_[i] = bgfx::createUniform(kCubes[i], bgfx::UniformType::Sampler);
    static constexpr std::array<const char *, 6> kOldCubes = {"s_fxCloudOldBaseA",  "s_fxCloudOldBaseB",
                                                              "s_fxCloudOldUpperA", "s_fxCloudOldUpperB",
                                                              "s_fxCloudOldRainA",  "s_fxCloudOldRainB"};
    for (size_t i = 0; i < kOldCubes.size(); ++i)
        s_old_cubes_[i] = bgfx::createUniform(kOldCubes[i], bgfx::UniformType::Sampler);
    const uint32_t black = 0;
    blank_ = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::RGBA8, 0, bgfx::copy(&black, sizeof black));
}

void Sky::Draw(bgfx::ViewId view, const std::array<glm::vec3, 3> &corners, bool flip_y)
{
    EnsureResources();
    EnsureGenerated();
    FollowDrift();
    if (!bgfx::isValid(program_))
        return;
    // The share of the generated layers' new cubes while they fade in over the ones before them.
    const float fade = std::clamp(
        std::chrono::duration<float>(std::chrono::steady_clock::now() - fade_begun_).count() / kDriftFade, 0.0f, 1.0f);
    const bool fading = !Textured() && fade < 1.0f && bgfx::isValid(old_cubes_[0]);
    CloudLayers clouds = Layers();
    // A game's layers show as their alpha says; the generated base and upper layers' alpha is cut at their cover's
    // threshold, broken up below their texels by the detail (fs_fx_sky.sc fxCloudDetail).
    const float upper_cover = weather_.clouds * generated_.upper.cover_share;
    CoverCut::Remap base = Textured() ? CoverCut::Remap{} : base_cut_.ForCover(weather_.clouds);
    CoverCut::Remap upper = Textured() ? CoverCut::Remap{} : upper_cut_.ForCover(upper_cover);
    if (fading)
    {
        // The cut and the brightness the cubes are drawn with move from the old cubes' to the new ones' as the cubes
        // themselves do: at the change's start the sky is the one drawn the frame before.
        const auto blend = [&](CoverCut::Remap from, CoverCut::Remap to) {
            return CoverCut::Remap{glm::mix(from.from, to.from, fade), glm::mix(from.scale, to.scale, fade)};
        };
        base = blend(old_base_cut_.ForCover(weather_.clouds), base);
        upper = blend(old_upper_cut_.ForCover(upper_cover), upper);
        for (auto [now, before] :
             {std::pair{&clouds.base, &old_generated_.base}, std::pair{&clouds.upper, &old_generated_.upper},
              std::pair{&clouds.rain, &old_generated_.rain}})
            now->radiance_scale = glm::mix(before->radiance_scale, now->radiance_scale, fade);
    }
    const float detail = Textured() ? 0.0f : kGeneratedCloudDetail;
    const WeatherInput &w = weather_;
    const bool sun_disc = bgfx::isValid(sun_disc_), moon_disc = bgfx::isValid(moon_disc_);
    // The camera's yaw from the direction through the view's centre (half way between two opposite corners' rays).
    const glm::vec3 forward = corners[1] + corners[2];
    const float yaw = std::atan2(forward.x, forward.z);
    std::array<glm::vec4, kSkyUniforms> u = {{
        {w.sun_dir, w.daylight},
        {w.moon_dir, w.exposure},
        {w.sky_day, kStarDensity},
        {w.sky_night, 0.0f},
        {w.sun_light, sun_disc ? w.sun_size : 0.0f},
        {w.moon_light, moon_disc ? w.moon_size : 0.0f},
        {w.haze, 1.0f / std::max(w.haze_height, 1e-3f), 1.0f / std::max(w.haze_edge, 0.05f), 0.0f},
        {w.fog_density, w.fog_base, w.fog_layer > 0.0f ? 1.0f / w.fog_layer : 0.0f, w.fog_max},
        {w.fog_start, w.fog_end, camera_height_, 0.0f},
        {w.fog_color, 0.0f},
        {std::cos(yaw), std::sin(yaw), GameCloudTerms(w, clouds) ? 1.0f : 0.0f,
         Textured() ? 0.0f : float(kUpperCloudSize)},
        {upper.from, base.from, 0.0f, w.rain_clouds},
        {upper.scale, base.scale, 1.0f, detail},
        w.cloud_look,
        w.cloud_transmission,
        w.cloud_sunset,
        w.cloud_day,
        {glm::vec3(w.cloud_twilight), clouds.ambient_strength},
        w.cloud_tint,
        {w.fill_color, w.fill_intensity},
        LayerUniform(clouds.upper, w.cloud_turn[0]),
        LayerUniform(clouds.base, w.cloud_turn[1]),
        LayerUniform(clouds.rain, w.cloud_turn[2]),
    }};
    for (int i = 0; i < kHazeAzimuths; ++i)
        u[size_t(23 + i)] = {state_.haze[size_t(i)], 0.0f};
    u[size_t(23 + kHazeAzimuths)] = {state_.mean * w.fog_sky_tint, 0.0f};
    u[size_t(24 + kHazeAzimuths)] = {state_.cloud_light, Textured() ? 0.0f : float(kBaseCloudSize)};
    // [33..36] the generated layers' drift since their cubes were made, divided by the height they are moved at
    // (upper, base; rain and the cross-fade), and the same for the cubes before them.
    const auto drift = [&](const std::array<glm::vec2, 3> &made, size_t i) {
        return Textured() ? glm::vec2(0.0f) : (w.cloud_shift[i] - made[i]) / kDriftHeight[i];
    };
    u[33] = {drift(made_shift_, 0), drift(made_shift_, 1)};
    u[34] = {drift(made_shift_, 2), fading ? fade : 1.0f, 0.0f};
    u[35] = {drift(old_shift_, 0), drift(old_shift_, 1)};
    u[36] = {drift(old_shift_, 2), 0.0f, 0.0f};
    bgfx::setUniform(u_sky_, u.data(), kSkyUniforms);
    // Without a sprite its disc is off (size 0); the sampler still needs a texture.
    bgfx::setTexture(1, s_sun_disc_, sun_disc ? sun_disc_ : blank_, kClampLinear);
    bgfx::setTexture(2, s_moon_disc_, moon_disc ? moon_disc_ : blank_, kClampLinear);
    // A layer without cubes (radiance scale 0 above) still needs a cube on its samplers: the base layer's.
    const std::array<const CloudLayer *, 3> layers = {&clouds.base, &clouds.upper, &clouds.rain};
    for (size_t i = 0; i < layers.size(); ++i)
    {
        const bool drawn = layers[i]->positive != bgfx::kInvalidHandle && layers[i]->negative != bgfx::kInvalidHandle;
        const CloudLayer &l = drawn ? *layers[i] : clouds.base;
        bgfx::setTexture(uint8_t(kFirstCube + 2 * i), s_cubes_[2 * i], {l.positive}, kClampLinear);
        bgfx::setTexture(uint8_t(kFirstCube + 2 * i + 1), s_cubes_[2 * i + 1], {l.negative}, kClampLinear);
    }
    // The cubes the generated layers fade in from (cloud_cubes order base, upper, rain as above; the new ones while
    // there are none).
    for (size_t i = 0; i < old_cubes_.size(); ++i)
        bgfx::setTexture(uint8_t(kFirstOldCube + i), s_old_cubes_[i],
                         fading ? old_cubes_[i] : bgfx::TextureHandle{clouds.base.positive}, kClampLinear);
    SubmitScreenTriangle(view, program_, BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_DEPTH_TEST_LEQUAL,
                         flip_y, &corners);
}

void Sky::BindAerial(const std::array<float, 16> &view)
{
    EnsureResources();
    bgfx::setUniform(u_aerial_, ComputeAerial(state_, camera_height_, view).u_fxAerial.data(), 3);
}

} // namespace storm::fx
