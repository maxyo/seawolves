// The atmosphere state of the weather (fx::SkyState: the place-and-hour grade, the hemisphere ambient, the aerial
// perspective), the uniforms of the emulator's FX_AERIAL variant and the drawn sky.
#pragma once

#include "storm/fx/cloud_cubes.hpp"
#include "storm/fx/sky_model.hpp"

#include <bgfx/bgfx.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <future>

namespace storm::fx
{

// The first of the six sampler stages Sky::BindCloudCover binds its cubes on (fs_fx_shaft_mask.sc).
inline constexpr uint8_t kShaftCloudStage = 2;

class Sky
{
  public:
    Sky() = default;
    ~Sky();
    Sky(const Sky &) = delete;
    Sky &operator=(const Sky &) = delete;

    // Once per frame. `camera_height`: the camera's y above the sea, for the haze layer.
    void Update(const WeatherInput &weather, float camera_height);
    const SkyState &State() const
    {
        return state_;
    }

    // The game's sun and moon sprites (bgfx::TextureHandle::idx, 0xffff: none, no disc). The caller keeps them alive.
    void SetDiscs(uint16_t sun, uint16_t moon);
    // A game's textured cloud layers; without a base layer the clouds are layers made here (GenerateClouds) by the
    // layers' seed, made anew when a call brings another seed, and so is the rain layer of a game without one (once).
    // The caller keeps the game's cubes alive.
    void SetCloudLayers(const CloudLayers &layers);
    // A game's baked cloud files (cloud_file.hpp; base, upper, rain, an empty path for a layer without one) as its
    // textured layers, read again only when they differ from the last call's. A file that cannot be read is
    // reported and its layer is drawn as SetCloudLayers draws a missing one.
    void SetCloudFiles(const std::array<std::filesystem::path, 3> &files);
    // The generated layers are made anew as they drift (Settings::cloud_remake: CloudRemakePeriod's share; 0: never,
    // they are drawn at their drift as far as it goes).
    void SetCloudRemake(float share);

    // FX_AERIAL variant of the fixed-function emulator: set u_fxAerial (needs the scene's world -> view matrix)
    // for the next draw call.
    void BindAerial(const std::array<float, 16> &view);

    // The sky into `view` behind what it holds (depth test at the far plane): the atmosphere, the stars by night, the
    // sun's and the moon's discs, the clouds, the haze band at the horizon and the height fog. `corners`: the world
    // directions through the view's bottom-left, bottom-right and top-left corners as D3D orients them; `flip_y`: the
    // backend's clip space is upside down to D3D's.
    void Draw(bgfx::ViewId view, const std::array<glm::vec3, 3> &corners, bool flip_y);

    // The cloud layers as the last Draw drew them, for the next draw call (the sun shafts' source,
    // fs_fx_shaft_mask.sc): u_fxCloudCover and each layer's opacity cube on stages kShaftCloudStage on. False before
    // the first Draw.
    bool BindCloudCover() const;

    void Shutdown();

  private:
    void EnsureResources();
    bool Textured() const; // the game's base layer's cubes are there
    void EnsureGenerated();
    // Asks for the generated layers anew every period of their drift, made in the background, and takes them in when
    // ready and the cubes before have faded in (fs_fx_sky.sc fxClouds).
    void FollowDrift();
    float Period(size_t layer) const;
    // The share layer `layer`'s new cubes are drawn with over its old ones.
    float Fade(size_t layer) const;
    // Uploads `made`'s `layers` as the generated layers.
    void KeepGenerated(const GeneratedClouds &made, CloudLayerSet layers);
    // Where the generated layer `layer` (upper, base, rain) is made now.
    glm::vec2 Ahead(size_t layer) const;
    CloudLayers Layers() const; // the game's layers (the generated rain layer where it has none), or the generated ones

    WeatherInput weather_{};  // this frame's
    WeatherInput computed_{}; // the one state_ was computed from
    SkyState state_{};
    bool state_valid_ = false;
    bgfx::TextureHandle sun_disc_ = BGFX_INVALID_HANDLE, moon_disc_ = BGFX_INVALID_HANDLE;
    CloudLayers clouds_{};
    float camera_height_ = 0.0f;
    bool resources_ = false;
    bgfx::UniformHandle u_aerial_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_sky_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_sun_disc_ = BGFX_INVALID_HANDLE, s_moon_disc_ = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle blank_ = BGFX_INVALID_HANDLE; // on a disc's sampler without its sprite
    // The generated layers (their cubes: base A, B, upper A, B, rain A, B), the seed the base and upper ones were
    // made by and their cuts by cover.
    CloudLayers generated_{};
    std::array<bgfx::TextureHandle, 6> generated_cubes_ = {{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
                                                            BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
                                                            BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    CoverCut base_cut_{}, upper_cut_{};
    // Per generated layer (upper, base, rain), metres each has drifted: where it was made, last asked for and taken
    // in, and whether its new cubes are fading in; the layers being made anew, their seed and shift; the cubes before
    // them (as generated_cubes_), where those were made; when the making began.
    std::array<glm::vec2, 3> made_shift_{}, asked_shift_{}, taken_shift_{};
    std::array<bool, 3> fading_{};
    std::future<GeneratedClouds> next_;
    CloudLayerSet next_layers_{};
    float remake_ = 0.0f;
    uint32_t next_seed_ = 0;
    std::array<glm::vec2, 3> next_shift_{}, old_shift_{};
    std::array<bgfx::TextureHandle, 6> old_cubes_ = {{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
                                                      BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    std::chrono::steady_clock::time_point next_begun_{};
    // The cubes before them' layers and cuts (as generated_, base_cut_, upper_cut_).
    CloudLayers old_generated_{};
    CoverCut old_base_cut_{}, old_upper_cut_{};
    // The old cubes' samplers (as s_cubes_).
    std::array<bgfx::UniformHandle, 6> s_old_cubes_ = {{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
                                                        BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    // The cloud files' layers, their paths and cubes (base A, B, upper A, B, rain A, B).
    CloudLayers file_layers_{};
    std::array<std::filesystem::path, 3> files_{};
    std::array<bgfx::TextureHandle, 6> file_cubes_ = {{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
                                                       BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    // base, upper, rain: positive, negative. Each starts invalid: a zeroed handle is uniform 0, not "none".
    std::array<bgfx::UniformHandle, 6> s_cubes_ = {{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
                                                    BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    bgfx::ProgramHandle program_ = BGFX_INVALID_HANDLE;
    // What the last Draw drew the clouds with, for BindCloudCover: the uniform and the opacity cubes (upper, base,
    // rain; the old ones).
    bool drawn_ = false;
    bgfx::UniformHandle u_cover_ = BGFX_INVALID_HANDLE;
    std::array<glm::vec4, 8> cover_{};
    std::array<bgfx::TextureHandle, 6> cover_cubes_{};
};

} // namespace storm::fx
