// Owner of the graphics effects package (renderer_bgfx/fx) inside the renderer: the requested and the
// effective settings, what the device supports, the per-frame inputs from the engine and the fx objects.
// The shim asks it what to set up (RendererState) and calls it at the scene boundary.
#pragma once

#include "effects/sea_depth_held.hpp"
#include "effects/place_bake.hpp"
#include "effects/lighting.hpp"
#include "storm/fx/capabilities.hpp"
#include "storm/fx/post_chain.hpp"
#include "storm/fx/self_test.hpp"
#include "storm/fx/settings.hpp"
#include "storm/fx/sky.hpp"
#include "storm/fx/sky_model.hpp"
#include "storm/fx/sea_depth.hpp"
#include "storm/fx/sea_wakes.hpp"
#include "effects/sea_height.hpp"
#include "effects/shore_wetness.hpp"
#include "effects/swash_chart.hpp"
#include "effects/scene_mirror.hpp"
#include "effects/sea_underlay.hpp"
#include "effects/ship_wake.hpp"
#include "effects/temporal.hpp"
#include "storm/render/effects.hpp"
#include "storm/render/program_cache.hpp"

#include <bgfx/bgfx.h>

#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace storm::effects
{

// The D3D projection `proj` in the backend's clip space for draws into the device's current target (world.cpp).
std::array<float, 16> BackendProjection(const shim::Device &device, const D3DMATRIX &proj);

// GPU time of the frame and of the effect passes, from bgfx view stats (option fx_gpu_profile=1, timer queries).
struct PassTimes
{
    double frame_ms = 0.0;
    double post_ms = 0.0;
    double smaa_ms = 0.0;      // the three SMAA passes
    double easu_ms = 0.0;      // FSR 1 upscale
    double rcas_ms = 0.0;      // FSR 1 sharpening
    double sea_wakes_ms = 0.0; // the hulls' wakes (fx::SeaWakes)
    uint16_t post_views = 0;
};

class Host
{
  public:
    static Host &instance();

    // After bgfx::init: detects what the device supports and constrains the request (logged once).
    void on_device_created();
    void shutdown();

    render::EffectsReport configure(int preset, const std::vector<render::EffectsOption> &options);
    void set_game(const render::EffectsGame &game);
    const render::EffectsGame &game() const
    {
        return game_;
    }
    bool honours(const std::vector<render::EffectsOption> &options) const;
    bool allows(const std::vector<render::EffectsOption> &options) const;
    const render::EffectsReport &report() const
    {
        return report_;
    }

    const fx::Settings &settings() const
    {
        return settings_;
    }
    const fx::Support &support() const
    {
        return support_;
    } // what settings() were constrained against
    const fx::RendererState &renderer_state() const
    {
        return renderer_state_;
    }
    // The post chain runs: an effect is on, or the game's underwater wobble (on every preset) is.
    bool post_active() const
    {
        return device_ready_ && (!settings_.PostIsIdentity() || wobble_.on);
    }
    // The post chain takes the scene with the game's camera: the scene holds its light in the camera's range
    // (fx_scene_out.sh).
    bool draws_camera() const
    {
        return device_ready_ && env_.grade && fx::PostChain::DrawsCamera(settings_);
    }
    void set_wobble(const render::EffectsWobble &wobble)
    {
        wobble_ = wobble;
    }
    // True once after a settings switch made MSAA, anisotropy or the render scale change (the shim rebuilds
    // what of the scene target differs, between frames).
    bool take_renderer_state_change()
    {
        const bool changed = renderer_state_changed_;
        renderer_state_changed_ = false;
        return changed;
    }

    void set_environment(const environment::State &state);
    // render::DrawSky on the device's current target and camera.
    void draw_sky();
    // The world of this frame ends before the post chain runs (Device::end_world): the sun shafts read it as it is now.
    // False when nothing reads it (no shafts, not the scene's picture): no copy view was made.
    bool capture_world(shim::Device &device);
    glm::vec3 sky_mean();
    glm::vec3 sky_horizon();
    void set_sky_discs(uint16_t sun, uint16_t moon)
    {
        sky_.SetDiscs(sun, moon);
    }
    void set_sky_clouds(const fx::CloudLayers &layers)
    {
        sky_.SetCloudLayers(layers);
    }
    void set_sky_cloud_files(const std::array<std::filesystem::path, 3> &files)
    {
        sky_.SetCloudFiles(files);
    }
    glm::vec3 scene_ambient() const
    {
        return environment::SideAmbient(env_);
    }
    const environment::State &environment() const
    {
        return env_;
    }
    void set_sun_glare(float glare, float ghosts)
    {
        sun_glare_ = glare;
        sun_ghosts_ = ghosts;
    }
    // Temporal anti-aliasing's jitter and motion vectors (effects/temporal.hpp).
    Temporal &temporal()
    {
        return temporal_;
    }
    // Per-pixel lighting and alpha to coverage of the fixed-function emulator (effects/lighting.hpp).
    SceneMirror &scene_mirror()
    {
        return scene_mirror_;
    }
    // Whether this frame's scene draws go under the sea too (effects/sea_underlay.hpp), and where.
    bool sea_underlay_ready(shim::Device &device)
    {
        return sea_underlay_.ready(device, post_, sea_underlay_cover(device));
    }
    const SeaUnderlay &sea_underlay() const
    {
        return sea_underlay_;
    }
    Lighting &lighting()
    {
        return lighting_;
    }
    // The location's bakes (effects/place_bake.hpp): its probes' visibility volume, which every lit and baked draw
    // binds, and the AO lobes on the same grid.
    PlaceBake &place()
    {
        return place_;
    }
    void new_place()
    {
        ao_wanted_ = ao_said_ = false;
    }
    // The place's probes with their occlusion lobes for the draws of this frame (null before they are ready, or when
    // off).
    const Visibility::Bound *ao_volume() const
    {
        return ao_bound_;
    }

    // Runs the post chain on `scene` into `target` starting at `first_view`; returns the number of views used.
    struct PostTargets
    {
        bgfx::TextureHandle scene_color = BGFX_INVALID_HANDLE;
        uint16_t width = 0, height = 0; // the scene: the internal size with Settings::render_height
        bgfx::FrameBufferHandle target = BGFX_INVALID_HANDLE;
        uint16_t target_width = 0, target_height = 0; // the display-size picture the interfaces draw on
        // Render scale: the scene's depth, which the chain writes into the target's depth (fx::PostChain::Frame).
        bgfx::TextureHandle scene_depth = BGFX_INVALID_HANDLE;
        bgfx::ViewId first_view = 0;
        // The scene's projection: the D3D row-vector matrix of the last perspective draw into the scene (its view is
        // the camera's, set_camera_view: that draw may be one in camera space, with an identity view).
        std::array<float, 16> projection{};
        // Settings::temporal: the scene's depth (also when the chain does not carry it to the target).
        bgfx::TextureHandle temporal_depth = BGFX_INVALID_HANDLE;
    };
    uint16_t submit_post(const PostTargets &targets);
    std::optional<fx::PostChain::Frame::Shafts> shafts(const std::array<float, 16> &projection) const;
    // The scene light (env_.light_dir) on the screen: its direction in view space and its position in clip space
    // (x, y in -1..1). False when it is behind the camera.
    bool light_on_screen(const std::array<float, 16> &projection, glm::vec3 &in_view, float &x, float &y) const;
    // Bookkeeping after bgfx::frame(): `scene_frame` = this presented frame had a 3D scene. A frame without one
    // (loading screen) makes the next scene a cut: its grade is applied at once, not blended in.
    void end_frame(bool scene_frame, uint32_t frame);
    // The system is low on memory: the post chain's targets the last frame did not use (all of them when it did not
    // run); their bytes.
    uint64_t release_post_targets();
    // Before bgfx::frame(), while a settings change is pending: prepares the programs of the new settings
    // (kProgramsPerFrame per frame; one per core without a scene on screen where the driver links side by side),
    // then runs their GPU self-test (fx::SelfTest, once per settings set), then makes them the active ones. Until
    // then the current settings keep drawing: a change never shows a frame that waits for shader links or a
    // picture of half-built targets.
    void advance_switch();
    // A requested settings change is not active yet (advance_switch).
    bool switching() const
    {
        return switching_;
    }
    // A one-line notice for the player when the self-test switched a stage off; empty when there is none.
    std::string take_notice()
    {
        std::string notice;
        notice.swap(notice_);
        return notice;
    }

    // World passes (world.cpp): drawn into the shim's current game view, in submission order.
    render::EffectsWorld world() const;
    render::EffectsSea sea() const;
    // Before each draw with the sea's pixel program (shaders/ports/fs_port_sea2.sc): sets its u_seaFx and,
    // for the soft edges, captures the scene distance behind the sea once per frame and target and binds it.
    // And the hulls' wakes (sea_wakes.sh): draws them once per frame (a view of their own) and binds their target.
    void prepare_sea(shim::Device &device);
    void capture_sea_reflection_face(shim::Device &device, int face, float near_plane, float far_plane);
    void set_sea_frame(const render::EffectsSeaFrame &frame);
    // The sea's height around the camera last drawn (render::EffectsSeaHeight; sea_height.hpp), in this frame or the
    // one before (a location's draws before the sea read the previous frame's); none in other scenes.
    std::optional<render::EffectsSeaHeight> sea_height() const;
    void set_camera_view(const glm::mat4 &view, const glm::vec3 &origin)
    {
        camera_view_ = view;
        camera_origin_ = origin;
    }
    const glm::mat4 &camera_view() const
    {
        return camera_view_;
    }
    void set_environment_frame(const std::optional<glm::mat4> &frame)
    {
        to_scene_.reset();
        if (frame)
            to_scene_ = glm::inverse(*frame);
    }
    bool environment_moves() const
    {
        return to_scene_.has_value();
    }
    glm::mat4 environment_view(const glm::mat4 &view) const
    {
        return to_scene_ ? view * *to_scene_ : view;
    }
    const glm::vec3 &camera_origin() const
    {
        return camera_origin_;
    }
    // The sea's soft edges and depth behind without a cut of the scene: what the scene draws before the sea (the
    // island, the town, the hulls) is drawn again, depth only, into a single-sample target of its own (Device::draw),
    // whose views run ahead of the scene (ViewSchedule) and which the sea's capture reads. True when the draw being
    // submitted goes there too: submit_sea_backdrop then submits it (`keep`: its bindings stay for a later copy).
    // Drawn in frames that follow one with a sea in the scene (kSeaBackdropFrames): the first frame of a sea has hard
    // edges.
    bool sea_backdrop(shim::Device &device, const shim::LayoutInfo &layout, bool vertex_port);
    void submit_sea_backdrop(shim::Device &device, bool skinned, uint64_t cull, bool keep);
    // The game clears the scene's depth (Device::Clear): the backdrop is cleared with it.
    void sea_backdrop_clear(const shim::Device &device, float z);

  private:
    // The steps of end_frame.
    void release_idle_post();
    void share_background_work();
    void poll_self_test(uint32_t frame);
    void end_weather_frame();
    void update_place();
    void profile_frame();
    static constexpr int kProgramsPerFrame = 1;
    static constexpr int kCachedProgramsPerFrame = 4; // binaries from the program cache load without a link
    void apply();
    // Makes `settings` the ones that draw; the shim follows a renderer-state change at the next Present.
    void activate(const fx::Settings &settings, const fx::Support &support);
    static bool needs_self_test(const fx::Settings &settings);
    // The sky behind the fx sky, the scene grade and the hemisphere ambient, from the last weather.
    const fx::SkyState &sky_state();
    fx::WeatherInput weather_input() const;
    bool has_weather() const
    {
        return weather_this_frame_ || weather_last_frame_;
    }
    // The current render target's view with the current D3D camera as its bgfx view transform.
    struct WorldPass
    {
        bgfx::ViewId view = 0;
        std::array<float, 16> view_mtx{}, projection{}; // projection: backend clip space
        glm::vec3 camera{};
        float near_plane = 0.1f, far_plane = 4000.0f;
    };
    bool begin_world_pass(WorldPass &pass, const render::EffectsMatrix &view, bool fresh = false);
    void update_sky(float camera_height);

    int preset_ = 0;
    std::vector<render::EffectsOption> options_;
    render::EffectsGame game_{};
    fx::Settings requested_{};
    fx::TextureProcessing processing_{}; // the texture processing of the request (apply)
    fx::Settings settings_{};            // the active ones: what draws
    fx::BackgroundProducts products_{};  // what settings_ make in the background (activate)
    bool products_logged_ = false;
    fx::Settings target_{}; // the request constrained to the device: active once prepared (advance_switch)
    bool switching_ = false;
    std::chrono::steady_clock::time_point switch_started_{};
    uint32_t switch_frames_ = 0;
    uint32_t switch_programs_ = 0;
    render::ProgramCacheStats switch_cache_{}; // at the previous advance_switch
    fx::RendererState renderer_state_{};
    // What the active settings (settings_) were constrained against, and what the requested ones (target_) are:
    // a settings switch makes both active together (activate), so what draws is always checked against the support
    // it was made for. A narrower support (fx_caps_profile, a failed self-test) waits for its settings like them.
    fx::Support support_{};
    fx::Support target_support_{};
    fx::Support support_device_{}; // what DetectSupport found
    fx::CapsProfile caps_profile_ = fx::CapsProfile::Device;
    bool msaa_broken_ = false; // the self-test found the multisampled scene target broken on this device
    bool post_broken_ = false; // ... or the post chain
    bool device_ready_ = false;
    bool renderer_state_changed_ = false;
    uint32_t profile_scene_views_ = 0, profile_scene_passes_ = 0; // of the scene target, since the last profile line
    bool profile_in_scene_ = false;
    std::map<std::string, double> profile_views_; // GPU ms per view name since the last profile line
    fx::SelfTest self_test_;
    fx::Settings tested_{};              // the settings of the running self-test
    std::vector<fx::Settings> verified_; // settings whose self-test passed on this device
    std::string notice_;                 // a stage the self-test switched off: a toast in debug builds (take_notice)
    float device_max_anisotropy_ = 0.0f; // shim::DeviceInfo::max_anisotropy
    render::EffectsReport report_{};
    environment::State env_{};
    // The direct light and the fog colour as the fixed-function pipeline's 0..1 gamma-encoded colours.
    glm::vec3 sun_display_{1.0f}, fog_display_{0.5f};
    glm::mat4 camera_view_{1.0f};       // render::SetEffectsCameraView
    glm::vec3 camera_origin_{0.0f};     // render::SetEffectsCameraView
    std::optional<glm::mat4> to_scene_; // the inverse of render::SetEnvironmentFrame's
    render::EffectsWobble wobble_{};    // set by the renderer every frame (Render.SeaEffect)
    bool weather_this_frame_ = false;   // an environment open to the sky since the last presented frame
    float sun_glare_ = 0.0f;            // SetEffectsSunGlare since the last presented frame
    float sun_ghosts_ = 0.0f;
    bool weather_last_frame_ = false;
    // The weather's wetness outdoors (Settings::wet_surfaces) to the draws.
    void update_wetness();
    bool wet_unsheltered_logged_ = false;
    bool scene_cut_pending_ = true;
    fx::PostChain post_;
    // Presented frames since the post chain last ran: its targets go after kPostIdleFrames without a scene (a menu
    // over a held picture, an interface screen), made again by the next scene frame.
    static constexpr uint32_t kPostIdleFrames = 120;
    uint32_t frames_without_post_ = 0;
    std::chrono::steady_clock::time_point next_thermal_summary_{}; // end_frame: the next thermal status line
    bool post_submitted_ = false;
    Lighting lighting_;
    Temporal temporal_;
    fx::Sky sky_;
    fx::SeaDepth sea_depth_;
    PlaceBake place_;
    const Visibility::Bound *ao_bound_ = nullptr;
    // Whether a draw of this place was seen that takes the AO volume (one without an occlusion of its own) or the
    // contact occlusion; the volume is baked only then. Per place: SetEffectsLocationGeometry starts it afresh.
    bool ao_wanted_ = false, ao_said_ = false;
    float camera_height_ = 0.0f; // of the last world pass
    // u_seaFx of the sea's pixel program (fs_port_sea2.sc).
    static constexpr uint16_t kSeaFxRows = 12;
    bgfx::UniformHandle u_sea_fx_ = BGFX_INVALID_HANDLE;
    // The sea's mirror (EffectsSeaFrame::mirror) and the black texture its unit gets without one.
    bgfx::UniformHandle s_sea_mirror_ = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle sea_no_mirror_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_sea_mirror_depth_ = BGFX_INVALID_HANDLE;
    bool sea_mirror_depth_logged_ = false;
    bgfx::UniformHandle s_sea_depth_ = BGFX_INVALID_HANDLE;
    // The capture of this frame: the target it was taken of and the view the sea continues in after it.
    SeaDepthHeld sea_depth_held_;
    // The scene's colour behind the sea where it is copied in this frame (SeaUnderlay::capture), and its sampler; the
    // sea's foam lace's (render::EffectsSeaFrame::foam_lace).
    SeaDepthHeld sea_scene_held_;
    bgfx::UniformHandle s_sea_scene_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_sea_lace_ = BGFX_INVALID_HANDLE;
    // The reflection cube's depth (capture_sea_reflection_face): the faces captured (bits, D3D order), the far plane of
    // their packing, an empty cube for the unit without them.
    uint32_t sea_reflection_faces_ = 0;
    float sea_reflection_far_ = 4000.0f;
    bgfx::UniformHandle s_sea_reflection_ = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle sea_no_reflection_ = BGFX_INVALID_HANDLE;
    bool sea_reflection_logged_ = false;
    bool sea_depth_logged_ = false;
    bool sea_after_scene_logged_ = false;
    // Under the loading cover: the backdrop and the depth capture left out (world.cpp).
    bool sea_depth_covered(const shim::Device &device);
    uint32_t sea_covered_frame_ = UINT32_MAX; // submitted frame of the last covered sea draw
    bool sea_cover_skip_ = false;             // ... and whether it left them out
    uint32_t sea_cover_skipped_ = 0;          // frames left out under the current cover
    // The sea backdrop: its depth target, the frame and camera of its current view.
    static constexpr uint64_t kSeaBackdropFrames = 60; // drawn while a sea was in the scene this many frames ago
    uint64_t sea_drawn_frame_ = 0;                     // the last frame (Context::frame_index) with a sea in the scene
    bool sea_drawn_ = false;
    bgfx::TextureHandle sea_backdrop_depth_ = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle sea_backdrop_fb_ = BGFX_INVALID_HANDLE;
    uint16_t sea_backdrop_width_ = 0, sea_backdrop_height_ = 0;
    uint32_t sea_backdrop_frame_ = UINT32_MAX; // submitted frame of the backdrop's current view
    uint16_t sea_backdrop_view_ = UINT16_MAX;
    std::array<float, 32> sea_backdrop_transform_{};
    float sea_backdrop_clear_z_ = -1.0f; // >= 0: the next backdrop view starts with this depth (sea_backdrop_clear)
    CasterMaterial sea_backdrop_material_{};
    std::vector<std::string> sea_backdrop_logged_;
    uint64_t sea_backdrop_draws_ = 0; // over the profile line's frames (fx_gpu_profile)
    void release_sea_backdrop();
    bool sea_backdrop_target(const shim::Device &device) const;
    bool sea_backdrop_armed(const shim::Device &device) const;
    // The view and the projection (the backend's) of the device's camera; the backdrop's view for them.
    std::array<float, 32> sea_backdrop_transform(const shim::Device &device) const;
    bool open_sea_backdrop_view(shim::Device &device, const std::array<float, 32> &transform);
    SeaUnderlay::Cover sea_underlay_cover(shim::Device &device);
    // The hulls' wakes: the sea's frame (set_sea_frame) and their target.
    void advance_sea_wakes(shim::Device &device);
    void set_sea_wakes_uniforms(shim::Device &device);
    fx::SeaWakes sea_wakes_;
    SeaHeight sea_height_;
    ShipWake ship_wake_;
    SceneMirror scene_mirror_;
    SeaUnderlay sea_underlay_;
    bool shafts_shown_ = false;    // the last sky drawn into the scene has the sun shafts over it
    bool ship_wake_ready_ = false; // this frame's ship wake target is drawn
    std::vector<render::EffectsShipWakeEmitter> ship_wake_emitters_;
    std::vector<render::EffectsShipFoamPatch> ship_foam_patches_;
    render::EffectsSeaHeight sea_height_drawn_{}; // the last one drawn, in frame sea_height_frame_
    uint32_t sea_height_frame_ = UINT32_MAX;
    ShoreWetness shore_wetness_; // the history over the sea height's square, for the shore materials
    SwashChart swash_chart_;
    std::optional<SwashChart::Chart> swash_; // the chart this frame's sea reads in ship_wake_'s target (none: no swash)
    uint32_t swash_frame_ = UINT32_MAX;      // the frame swash_ is of
    double sea_wake_time_ = 0.0;             // game seconds the wakes age by
    bool sea_wakes_ready_ = false;           // this frame's wake target holds wakes
    render::EffectsSeaFrame sea_frame_{};
    std::vector<render::EffectsWaveSource> sea_sources_;
    std::vector<fx::WaveSource> sea_hulls_;
    uint32_t sea_frame_set_ = UINT32_MAX;   // submitted frame of the last set_sea_frame
    uint32_t sea_wakes_frame_ = UINT32_MAX; // ... of the last frame the wakes were drawn in
    bgfx::UniformHandle u_sea_wake_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_sea_wake_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_sea_ship_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_sea_swash_ = BGFX_INVALID_HANDLE;
    // The fx view transform last set on a shim view this frame: another camera in the same view needs a new view.
    bgfx::ViewId transform_view_ = UINT16_MAX;
    std::array<float, 32> transform_{};
    bgfx::ViewId last_post_first_ = 0;
    uint16_t last_post_views_ = 0;
    PassTimes times_{};
    static constexpr int kProfileFrames = 30;
    bool profile_ = false;
    int profile_count_ = 0;
    int profile_gpu_frames_ = 0;
    int profile_view_frames_ = 0; // frames of the line with per-view results (shim/gpu_passes.hpp samples them)
    double profile_sum_frame_ = 0.0, profile_sum_post_ = 0.0, profile_sum_cpu_ = 0.0;
    double profile_sum_smaa_ = 0.0, profile_sum_easu_ = 0.0, profile_sum_rcas_ = 0.0, profile_sum_sea_wakes_ = 0.0;
    std::array<uint16_t, 4> last_post_size_{}; // scene width, height, target width, height of the last post chain
    uint64_t profile_draws_ = 0;
};

} // namespace storm::effects
