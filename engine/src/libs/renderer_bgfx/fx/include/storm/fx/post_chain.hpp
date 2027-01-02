// Post-processing chain: bloom, sun shafts, tone curve, colour grades, dither, SMAA, the FSR 1 upscale and
// sharpening, lens flare. Requests it cannot honour (ValidateSettings) are logged as errors, never quietly replaced.
// Design: fx/README.md, "Post chain".
#pragma once

#include "storm/fx/color_lut.hpp"
#include "storm/fx/halos.hpp"
#include "storm/fx/surface_halos.hpp"
#include "storm/fx/window_rays.hpp"
#include "storm/fx/settings.hpp"
#include "storm/fx/temporal_upscale.hpp"

#include <bgfx/bgfx.h>

#include <array>
#include <memory>
#include <vector>

namespace storm::fx
{

class PostChain
{
  public:
    // Views consumed at most by one Submit(): a contiguous range the caller reserves.
    static constexpr uint16_t kMaxViews = 29 + TemporalUpscale::kMaxViews;

    // The sky alone, small: a target at the shafts' size for a scene of `width` x `height`, which the caller draws the
    // sky into as it draws it into the scene (gamma encoded, the clouds' share in the alpha), and says so
    // (SmallSkyDrawn). The next Submit's shafts take a pixel as open sky by how little the world darkened it
    // (CaptureWorld); the water look sees it where nothing lies under the sea (effects/sea_underlay.hpp).
    struct SmallSkyTarget
    {
        bgfx::FrameBufferHandle target = BGFX_INVALID_HANDLE;
        uint16_t width = 0, height = 0;
    };
    SmallSkyTarget PrepareSmallSky(const Settings &settings, uint16_t width, uint16_t height);
    void SmallSkyDrawn()
    {
        small_sky_submit_ = submits_ + 1; // drawn while the game draws the frame, Submit comes after it
    }
    // It was drawn for the next Submit.
    bool HasSmallSky() const
    {
        return small_sky_submit_ == submits_ + 1 && bgfx::isValid(small_sky_.fb);
    }
    bgfx::TextureHandle SmallSky() const
    {
        return bgfx::getTexture(small_sky_.fb);
    }
    // `from` over the whole of `view`, filtered where their sizes differ. False: nothing was submitted.
    bool Copy(bgfx::ViewId view, bgfx::TextureHandle from);
    // The world as the next Submit's shafts see it: the scene target copied in `view` where the world ends before the
    // chain runs (an interface drawn into the scene first), so that what the interface draws over the sky throws no
    // ray. Without it the shafts read the scene the chain is given. Returns the copy's texture.
    bgfx::TextureHandle CaptureWorld(const Settings &settings, bgfx::ViewId view, bgfx::TextureHandle scene,
                                     uint16_t width, uint16_t height);

    struct Frame
    {
        bgfx::TextureHandle scene_color = BGFX_INVALID_HANDLE; // RGBA8, gamma encoded, the game's offscreen target
        uint16_t scene_width = 0; // its size: smaller than the target with Settings::render_height
        uint16_t scene_height = 0;
        bgfx::FrameBufferHandle target = BGFX_INVALID_HANDLE; // invalid = back buffer
        uint16_t target_width = 0;
        uint16_t target_height = 0;
        bgfx::ViewId first_view = 0;
        bool flip_v = false; // mirror the final image vertically (when the caller's own blit would)
        // Render scale: the scene's depth (sampleable, the scene's size), written into the depth attachment of `target`
        // (which then has one, with a stencil) by the pass that writes the target's every pixel at its size: RCAS, or
        // EASU without sharpening. Its stencil is cleared. Invalid: the target's depth is left alone.
        bgfx::TextureHandle scene_depth = BGFX_INVALID_HANDLE;
        // Lens flare: sun position in scene uv (0..1, origin top-left), 0..1 visibility (0 when
        // the sun is behind the camera, below the horizon or under clouds) and the sun's colour (0..1, the game's).
        glm::vec3 sun_color{1.0f, 0.9f, 0.7f};
        std::array<float, 2> sun_uv{0.5f, 0.5f};
        float sun_visibility = 0.0f;
        // Lens flare only: 0..1, how much of the sun the camera sees past terrain, buildings and sails (the
        // engine's sun glow traces it), for the glare; the flare ghosts take `sun_ghosts` (0 where the game's
        // weather has no flare).
        float sun_glare = 0.0f;
        float sun_ghosts = 0.0f;
        // Settings::scene_grading: the grade of the place and hour, e.g. SceneGrade(sky.State(), overcast,
        // interior). Once the drift shows in 8-bit output the table is rebuilt in the background,
        // kLutSlicesPerFrame blue slices per frame, and swapped in when complete.
        ColorGrade scene_grade{};
        // A game's ACES camera (Settings::tonemap and scene_grading): replaces our tone curve and the scene grade; the
        // table then maps the log of the scene's light (FX_ACES). Followed like the scene grade.
        std::optional<AcesCamera> aces;
        // A game's bloom of the hour (its lighting presets), only with `aces` (it acts on the scene's light): its
        // bright pass with a soft knee of threshold * soft_threshold below the threshold, and its composite, which
        // replaces kGameBloomShare of the picture by the glow times the intensity.
        struct GameBloom
        {
            float intensity = 0.0f, threshold = 1.0f, soft_threshold = 1.0f;
        };
        std::optional<GameBloom> game_bloom;
        // The shafts of the sun or moon (Settings::sun_shafts, with the scene's depth and the sky of PrepareSmallSky):
        // the light in view space (D3D's, +z ahead), the world's up, the scene's projection terms and the hour's
        // settings (README «Sun shafts»).
        struct Shafts
        {
            std::array<float, 3> light{};
            std::array<float, 3> up{};                  // the world's up in view space (above it the sky)
            std::array<float, 2> uv{0.5f, 0.5f};        // the light on screen, as sun_uv
            float inv_proj_x = 1.0f, inv_proj_y = 1.0f; // 1 / projection[0][0], 1 / projection[1][1]
            float depth_a = 0.0f, depth_b = 0.0f;       // view depth = depth_a / (depth - depth_b)
            float radius = 0.12f;                       // the source's radius (radians)
            float intensity = 0.0f;                     // times the screen window and the light's height
            float length = 1.0f, falloff = 2.0f, near_fade = 20.0f;
            glm::vec3 color{1.0f};
        };
        std::optional<Shafts> shafts;
        // The lamps' glows (Settings::lamp_halos, with the scene's depth), laid over the composite's picture.
        Halos *halos = nullptr;
        std::span<const Halo> glows;
        SurfaceHalos *surface_halos = nullptr; // the lamps whose own surface shines, copied already
        // The daylight before a room's windows (Settings::window_rays), with the glows.
        WindowRays *window_rays = nullptr;
        std::span<const WindowRay> rays;
        WindowRays::Camera rays_camera{};
        glm::vec3 rays_color{0.0f};
        // A cut (location loaded, interior entered, the camera jumped): the scene grade is applied in this
        // frame instead of being followed in the background; the temporal upscaler keeps no history.
        bool scene_cut = false;
        // Settings::temporal: the scene was jittered (velocity valid) and the upscaler takes its depth, motion vectors,
        // jitter and projection (TemporalUpscale::Input; its sizes and colour come from this frame).
        TemporalUpscale::Input temporal{};
        // The game's underwater screen wobble (Render.SeaEffect), on every preset: the legacy look. amplitude is
        // the wave height as a fraction of the picture size (the game's SeaEffectSize), phase in radians. The
        // rest of the chain processes the wobbled picture.
        struct Wobble
        {
            bool on = false;
            float amplitude = 0.0f;
            float phase = 0.0f;
        } wobble;
    };
    static constexpr int kLutSlicesPerFrame = 2;
    static constexpr float kGameBloomShare = 0.04f; // the share of the scene Caribbean Legend adds as bloom

    PostChain() = default;
    ~PostChain();
    PostChain(const PostChain &) = delete;
    PostChain &operator=(const PostChain &) = delete;

    // Submits the passes for this frame and returns the number of views used,
    // starting at frame.first_view. Call once per frame after the scene views.
    uint16_t Submit(const Settings &settings, const Frame &frame);

    // Creates the programs Submit() will need for `settings` (each takes a shader link on the GPU driver), at most
    // `budget` of them; `budget` is reduced by the number created. True once all of them exist. A settings switch
    // prepares them while the previous settings are still drawn, so the first frame of the new ones links nothing.
    bool Prepare(const Settings &settings, int &budget);
    // A frame with a game's camera (Frame::aces) is composited by it under these settings: its scene then holds its
    // light in the camera's range (fx_scene_out.sh).
    static bool DrawsCamera(const Settings &settings);
    // Uses the programs of `owner` (the game's chain): another chain on the same device (the GPU self-test) then
    // links nothing of its own.
    void SharePrograms(const PostChain &owner)
    {
        programs_ = owner.programs_;
    }
    // The plain copy (vs_fx_screen + fs_fx_copy) of the shared programs.
    bgfx::ProgramHandle CopyProgram();

    // Releases every GPU object (they are re-created by the next Submit); shared programs go with the last chain
    // that uses them.
    void Shutdown();
    // Releases the render targets no Submit() used in its last `idle_submits` calls (0: all of them); the next Submit
    // that needs one makes it again. Returns their bytes. Submit() itself releases those idle for kIdleSubmits (the
    // passes of the previous settings after a switch, the wobble after leaving the water).
    uint64_t ReleaseTargets(uint32_t idle_submits);
    static constexpr uint32_t kIdleSubmits = 120;

  private:
    // The passes of Submit.
    bool SubmitWobble(Frame &frame, bgfx::ViewId &view, bool copy_only);
    int SubmitBloom(const Settings &settings, const Frame &frame, bgfx::ViewId &view);
    void SubmitComposite(const Settings &settings, const Frame &frame, bgfx::ViewId &view, int levels,
                         bool composite_is_final);
    bgfx::TextureHandle SubmitSmaa(const Frame &frame, bgfx::ViewId &view, bgfx::TextureHandle current, bool upscale,
                                   bool then_sharpen);
    void SubmitFsr(const Settings &settings, const Frame &frame, bgfx::ViewId &view, bgfx::TextureHandle current,
                   bool upscale, bool temporal, bool then_sharpen);
    void SubmitLensFlare(const Settings &settings, const Frame &frame, bgfx::ViewId &view);
    bool SubmitGlows(const Frame &frame, bgfx::ViewId &view);
    bool SubmitShafts(const Settings &settings, const Frame &frame, bgfx::ViewId &view);
    struct Target
    {
        bgfx::FrameBufferHandle fb = BGFX_INVALID_HANDLE;
        uint16_t width = 0;
        uint16_t height = 0;
        uint8_t bytes_per_pixel = 4;
        uint32_t used = 0; // submits_ when a Submit last used it
    };
    uint32_t submits_ = 0;
    void EnsureTarget(Target &target, uint16_t width, uint16_t height,
                      bgfx::TextureFormat::Enum format = bgfx::TextureFormat::RGBA8);
    void EnsureSmaaTables();
    void EnsureLut(const Settings &settings, const Frame &frame);
    bgfx::ProgramHandle Program(int index);
    void EnsureUniforms();
    void BindSceneDepth(bgfx::ViewId view, bgfx::TextureHandle depth); // Frame::scene_depth, in the pass that writes it

    static constexpr int kMaxBloomLevels = 6;
    // The chain's programs; the lens flare's is the last one. Shared by the chains of one device (SharePrograms):
    // destroyed with the last chain that uses them.
    struct Programs
    {
        static constexpr int kCount = 25;
        std::array<bgfx::ProgramHandle, kCount> handles{};
        Programs()
        {
            handles.fill(BGFX_INVALID_HANDLE);
        }
        ~Programs();
        Programs(const Programs &) = delete;
        Programs &operator=(const Programs &) = delete;
    };
    std::shared_ptr<Programs> programs_ = std::make_shared<Programs>();
    bool uniforms_loaded_ = false;
    std::array<Target, kMaxBloomLevels + 1> bloom_{};
    Target graded_{};     // composite output when another pass follows
    Target smaa_edges_{}; // SMAA edges (RG8 where it renders) and blending weights, scene size
    Target smaa_weights_{};
    Target antialiased_{};                                // SMAA output when the upscale or sharpening follows
    Target upscaled_{};                                   // EASU output when sharpening follows, target size
    TemporalUpscale temporal_;                            // Arm ASR in EASU's place (Settings::temporal)
    bgfx::TextureHandle smaa_area_ = BGFX_INVALID_HANDLE; // the reference's precomputed tables (RG8, R8)
    bgfx::TextureHandle smaa_search_ = BGFX_INVALID_HANDLE;
    Target wobbled_{}; // the wobbled scene when more passes follow
    // The shafts (Settings::sun_shaft_divisor): the sky alone (PrepareSmallSky), the source with the open share of each
    // texel and the source's shape, the smeared light (R8).
    Target small_sky_{}, shaft_mask_{}, shafts_{};
    // The shown share of the source: the grid's column sums (kShaftShareColumns x 1), then the share (1 x 1).
    static constexpr uint16_t kShaftShareColumns = 128;
    Target shaft_columns_{}, shaft_share_{};
    Target glows_{};                                  // the lamps' glows, half the scene's size
    bool glows_drawn_ = false;                        // this frame's composite lays glows_ over its picture
    Target shaft_world_{};                            // CaptureWorld, the scene's size
    uint32_t shaft_world_submit_ = UINT32_MAX;        // submits_ when CaptureWorld last wrote shaft_world_
    uint32_t small_sky_submit_ = UINT32_MAX;          // the Submit the sky in small_sky_ was drawn for
    bgfx::TextureHandle black_ = BGFX_INVALID_HANDLE; // the shafts, or the glows, of a frame without them
    bool shafts_drawn_ = false;                       // this frame's composite adds shafts_
    bool reported_depth_ = false, reported_sky_ = false, reported_glow_depth_ = false;
    bgfx::UniformHandle s_glows_ = BGFX_INVALID_HANDLE, u_glow_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_shafts_ = BGFX_INVALID_HANDLE, s_shaft_sky_ = BGFX_INVALID_HANDLE,
                        u_shaft_light_ = BGFX_INVALID_HANDLE, u_shaft_up_ = BGFX_INVALID_HANDLE,
                        u_shaft_view_ = BGFX_INVALID_HANDLE, u_shaft_blur_ = BGFX_INVALID_HANDLE,
                        u_shaft_depth_ = BGFX_INVALID_HANDLE, u_shaft_color_ = BGFX_INVALID_HANDLE,
                        u_shaft_share_ = BGFX_INVALID_HANDLE, s_shaft_share_ = BGFX_INVALID_HANDLE;
    bool reported_share_taps_ = false;
    bgfx::TextureHandle lut_ = BGFX_INVALID_HANDLE;
    ColorGrade lut_grade_{}; // the player's grade in lut_
    SceneLook lut_scene_{};
    SceneLook pending_scene_{}; // the scene's look being built into pending_texels_
    bool aces_seen_ = false;    // a frame asked for an ACES camera: Prepare makes its composite too
    bool game_bloom_seen_ = false;
    std::vector<uint8_t> pending_texels_;
    int pending_slice_ = -1; // next blue slice to build; -1: no rebuild in progress
    uint32_t frame_counter_ = 0;
    bgfx::UniformHandle u_dither_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_wobble_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_scene_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_bloom_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_lut_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_bloom_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_shafts_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_tone_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_lut_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_smaa_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_smaa_edges_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_smaa_area_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_smaa_search_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_smaa_weights_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fsr_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_fsr_out_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_scene_depth_ = BGFX_INVALID_HANDLE;
    bool reported_lut_ = false;
};

} // namespace storm::fx
