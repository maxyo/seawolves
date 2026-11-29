#include "storm/fx/sky.hpp"

#include "gpu_util.hpp"

#include "storm/fx/cloud_file.hpp"

#include "storm/render/log.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace storm::fx
{
using namespace detail;

namespace
{
constexpr uint16_t kSkyUniforms = 24 + kHazeAzimuths; // u_fxSky, fs_fx_sky.sc
constexpr uint8_t kFirstCube = 3;                     // s_fxCloud*, fs_fx_sky.sc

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

// One cube of RGBA8 faces (cloud_cubes.hpp's order) with the given creation flags.
bgfx::TextureHandle Cube(const std::vector<uint8_t> &texels, int size, uint64_t flags)
{
    return bgfx::createTextureCube(uint16_t(size), false, 1, bgfx::TextureFormat::RGBA8, flags,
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
            // The file's responses are linear.
            file_cubes_[2 * i] = Cube(file->cube.a, file->cube.size, 0);
            file_cubes_[2 * i + 1] = Cube(file->cube.b, file->cube.size, 0);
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
    if (!Drawn(layers.rain))
        layers.rain = generated_.rain;
    return layers;
}

void Sky::EnsureGenerated()
{
    // The base layer for a game without its own; the rain layer for one without its own rain layer.
    const bool base = !Textured() && !bgfx::isValid(generated_cubes_[0]);
    const bool rain = (!Textured() || !Drawn(clouds_.rain)) && !bgfx::isValid(generated_cubes_[2]);
    if (!base && !rain)
        return;
    const auto started = std::chrono::steady_clock::now();
    const GeneratedClouds made = GenerateClouds(base);
    // The responses are sRGB-encoded, the alpha linear (cloud_cubes.hpp).
    constexpr uint64_t kSrgb = BGFX_TEXTURE_SRGB;
    if (base)
    {
        generated_cover_.threshold = made.threshold;
        generated_cubes_[0] = Cube(made.base.a, made.base.size, kSrgb);
        generated_cubes_[1] = Cube(made.base.b, made.base.size, kSrgb);
        generated_.base = {generated_cubes_[0].idx, generated_cubes_[1].idx, made.base.radiance_scale, 0.0f, false};
        generated_.base.means = GeneratedMeans(kCumulusPositive, kCumulusNegative);
        generated_.base.generated = true;
    }
    if (rain)
    {
        generated_cubes_[2] = Cube(made.rain.a, made.rain.size, kSrgb);
        generated_cubes_[3] = Cube(made.rain.b, made.rain.size, kSrgb);
        generated_.rain = {generated_cubes_[2].idx, generated_cubes_[3].idx, made.rain.radiance_scale, 0.0f, false};
        generated_.rain.means = GeneratedMeans(kRainPositive, kRainNegative);
        generated_.rain.generated = true;
    }
    generated_.ambient_strength = kGeneratedCloudAmbient;
    render::Log().info("fx: sky clouds made in {:.0f} ms ({})",
                       std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count(),
                       base ? "base and rain layers" : "the rain layer: the game's clouds have none");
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
    const uint32_t black = 0;
    blank_ = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::RGBA8, 0, bgfx::copy(&black, sizeof black));
}

void Sky::Draw(bgfx::ViewId view, const std::array<glm::vec3, 3> &corners, bool flip_y)
{
    EnsureResources();
    EnsureGenerated();
    if (!bgfx::isValid(program_))
        return;
    const CloudLayers clouds = Layers();
    // A game's layers show as their alpha says; the generated base layer's alpha is cut at its cover's threshold.
    const GeneratedClouds::Remap base =
        Textured() ? GeneratedClouds::Remap{} : generated_cover_.ForCover(weather_.clouds);
    const WeatherInput &w = weather_;
    const bool sun_disc = bgfx::isValid(sun_disc_), moon_disc = bgfx::isValid(moon_disc_);
    // The camera's yaw from the direction through the view's centre (half way between two opposite corners' rays).
    const glm::vec3 forward = corners[1] + corners[2];
    const float yaw = std::atan2(forward.x, forward.z);
    std::array<glm::vec4, kSkyUniforms> u = {{
        {w.sun_dir, w.daylight},
        {w.moon_dir, w.exposure},
        {w.sky_day, kStarDensity},
        {w.sky_night, w.celestial_cycle ? 1.0f : 0.0f},
        {w.sun_light, sun_disc ? w.sun_size : 0.0f},
        {w.moon_light, moon_disc ? w.moon_size : 0.0f},
        {w.haze, 1.0f / std::max(w.haze_height, 1e-3f), 1.0f / std::max(w.haze_edge, 0.05f), 0.0f},
        {w.fog_density, w.fog_base, w.fog_layer > 0.0f ? 1.0f / w.fog_layer : 0.0f, w.fog_max},
        {w.fog_start, w.fog_end, camera_height_, 0.0f},
        {w.fog_color, 0.0f},
        {std::cos(yaw), std::sin(yaw), 0.0f, 0.0f},
        {0.0f, base.from, 0.0f, w.rain_clouds},
        {1.0f, base.scale, 1.0f, 0.0f},
        w.cloud_look,
        w.cloud_transmission,
        w.cloud_sunset,
        w.cloud_day,
        {glm::vec3(w.cloud_twilight), clouds.ambient_strength},
        w.cloud_tint,
        {w.fill_color, state_.cloud_fill},
        LayerUniform(clouds.upper, w.cloud_turn[0]),
        LayerUniform(clouds.base, w.cloud_turn[1]),
        LayerUniform(clouds.rain, w.cloud_turn[2]),
    }};
    for (int i = 0; i < kHazeAzimuths; ++i)
        u[size_t(23 + i)] = {state_.haze[size_t(i)], 0.0f};
    u[size_t(23 + kHazeAzimuths)] = {state_.mean * w.fog_sky_tint, 0.0f};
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
    SubmitScreenTriangle(view, program_, BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_DEPTH_TEST_LEQUAL,
                         flip_y, &corners);
}

void Sky::BindAerial(const std::array<float, 16> &view)
{
    EnsureResources();
    bgfx::setUniform(u_aerial_, ComputeAerial(state_, camera_height_, view).u_fxAerial.data(), 3);
}

} // namespace storm::fx
