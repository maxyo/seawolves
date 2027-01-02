#pragma once

#include "backend_select.hpp"
#include "bone_palettes.hpp"
#include "frame_overlap.hpp"
#include "shim.hpp"
#include "storm/fx/temporal.hpp"
#include "storm/render/frame_owner.hpp"
#include "storm/render/missing_texture.hpp"
#include "view_schedule.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

struct SDL_Window;

namespace storm::effects
{
struct FfDraw;
class Lighting;
class SceneCopy;
class Upscales;
} // namespace storm::effects

namespace storm::render
{
struct EffectsInstances;
}

namespace storm::shim
{

// Texture units: 0..4 2D stage N, 5..7 cube of stage 0..2, 8..10 volume of stage 0..2,
// 11 cube of stage 3, 12 volume of stage 4 (pixel ports), 13 D3DVERTEXTEXTURESAMPLER0 read by vertex shaders (s_vtex:
// the bone palette of skinned draws, ff_skin.sh; the sea's height field, sea_surface.sh).
inline constexpr uint32_t kSamplerUnits = 14;
inline constexpr uint32_t kVertexTextureUnit = 13;
// D3DVERTEXTEXTURESAMPLER1 of the sea's vertex port (s_vtex1: the shore, sea_surface.sh): unit 15, which only the lit
// draws' shadow maps (ff_lamps.sh) use otherwise; 14 is the sea's own scene depth.
inline constexpr uint32_t kShoreTextureUnit = 15;

// The GPU copies of the instance buffers (instances.cpp) go with the device; their next draw makes them again.
void ReleaseInstanceBuffers();

// What the GPU and its driver say about themselves. OpenGL ES: read once on bgfx's render thread (the only thread
// with the GL context). Vulkan: from the probe made before bgfx::init (backend_select.hpp). Empty strings on the
// headless Noop backend.
struct DeviceInfo
{
    bool vulkan = false;
    // OpenGL ES: glGetString(GL_VENDOR / GL_RENDERER / GL_VERSION). Vulkan: "vendor 0x5143", the device name,
    // "Vulkan 1.3.128, driver 0x80273000".
    std::string vendor, renderer, version;
    std::string extensions;      // OpenGL ES only: glGetString(GL_EXTENSIONS)
    bool anisotropy = false;     // anisotropic filtering (EXT_texture_filter_anisotropic / samplerAnisotropy)
    float max_anisotropy = 0.0f; // the device's highest level; 0 without anisotropy
    // Textures a vertex shader can sample (bgfx's GL backend has no caps bit for it): OpenGL ES
    // GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, Vulkan maxPerStageDescriptorSampledImages.
    int vertex_texture_units = 0;
    // A whole name of the OpenGL ES extension list.
    bool has_extension(const char *name) const;
};

// Owns bgfx::init/shutdown, the surface and the frame-owner contract.
//
// Threads. bgfx runs multithreaded (BGFX_CONFIG_MULTITHREADED): the game thread only records frames;
// bgfx::frame() hands a frame to bgfx's render thread, which owns the EGL context, executes the GL backend and
// presents, after bgfx::frame() has returned. The render thread reports each finished frame
// (render_frame_done, patches/bgfx-render-thread-hooks.patch); the surface is given back to Android, and Swappy's
// window taken away, only when every frame handed over is finished. Nothing outside bgfx calls GL or EGL.
// render_thread=0 (set_render_thread) keeps bgfx single-threaded for measurements: the backend then runs inside
// bgfx::frame() on the game thread.
class Context final : public render::FrameOwner
{
  public:
    static Context &instance();

    // Before the device exists (render::SetRenderThread): false = bgfx renders on the game thread.
    void set_render_thread(bool enabled);
    bool render_thread() const
    {
        return render_thread_active_;
    }
    // render::SetFrameOverlap: -1 chosen per frame (FrameOverlap), 0 never, 1 always. Any time.
    void set_frame_overlap(int mode);
    // render::SetRenderBackend. Before the device exists.
    void set_backend(render::Backend backend, std::filesystem::path state_directory);
    // render::FailRenderBackendSelfTest. Before the device exists.
    void fail_self_test(bool fail)
    {
        fail_self_test_ = fail;
    }
    // render::SetVulkanAsyncPipelines.
    void set_async_pipelines(bool enabled);
    bool async_pipelines() const
    {
        return async_pipelines_;
    }
    // The backend the device runs and why (render::RenderBackendChoice); empty before.
    const render::BackendChoice &backend_choice() const
    {
        return backend_choice_;
    }
    // Any thread, the device on Vulkan: the driver failed the game after its start (a bgfx FATAL, ProgramCache::fatal).
    // Logged at error and recorded for this device and driver (backend_select.hpp VulkanStartGuard), so the next
    // start runs OpenGL ES until the driver changes or «Очистить кэш». False when nothing could be recorded (not on
    // Vulkan, no cache directory).
    bool vulkan_failed(const std::string &why);
    // Valid from init on.
    const DeviceInfo &device_info() const
    {
        return device_info_;
    }
    // Any thread: a frame handed to the render thread is not finished yet (rendered and presented).
    bool frames_in_flight()
    {
        std::lock_guard lock(release_mutex_);
        return !render_idle();
    }
    // Any thread: a bgfx::reset of the surface waits for the frame that applies it.
    bool surface_reset_pending()
    {
        std::lock_guard lock(release_mutex_);
        return reset_unapplied_;
    }

    BonePalettes &bone_palettes()
    {
        return bone_palettes_;
    }
    // Called on the game thread right before every bgfx::frame() (a present or a flush for a read-back): the last
    // moment to set what the whole frame reads (frame uniforms, effects::Lighting::before_frame).
    void set_before_frame(void (*hook)())
    {
        before_frame_ = hook;
    }

    bool init(SDL_Window *window, uint32_t width, uint32_t height, bool vsync);
    // Host checks without a display (tests/renderer_bgfx): bgfx's Noop renderer, no window, no surface events.
    bool init_headless(uint32_t width, uint32_t height);
    void shutdown();
    bool ready() const
    {
        return initialised_ && surface_.valid;
    }
    bool initialised() const
    {
        return initialised_;
    }
    void resize(uint32_t width, uint32_t height);
    // Re-applies the reset flags (graphics effects changed the anisotropy) without a size change.
    void refresh_reset_flags();
    // Presents in step with the display or not, from the next frame (render::SetVSync).
    void set_vsync(bool on);
    bool vsync() const
    {
        return vsync_;
    }
    // Any thread: the display density changed; the game thread re-reads it at its next safe point.
    void request_density_refresh();
    // Any thread: Android handed over a surface; restore once SDL holds its native window. A surfaceDestroyed after
    // this request drops it (the window SDL may still hand out is the one going away): the next one restores.
    void request_surface_restore();
    // render::HoldGamePicture: asked by the application, kept by the Device (Device::Present).
    void hold_picture(bool hold)
    {
        hold_requested_ = hold;
    }
    bool hold_requested() const
    {
        return hold_requested_;
    }
    // A scene draw whose Vulkan pipeline does not exist may be left out of the frame until it does (kPipelineMayWait).
    bool scene_pipelines_may_wait() const
    {
        return device_info().vulkan && async_pipelines_ && !hold_requested_;
    }
    void set_picture_held(bool held)
    {
        picture_held_ = held;
    }
    bool picture_held() const
    {
        return hold_requested_ && picture_held_;
    }
    // The game picture the last present() composited (host checks: which picture a frame showed).
    bgfx::TextureHandle presented_game_color() const
    {
        return presented_game_color_;
    }
    // Surface lifecycle (Android): pause stops presenting, resume re-attaches the native window.
    void surface_lost();
    // Marks the surface for re-attachment; the actual bgfx reset happens once SDL holds a native window. Only the
    // surface of the last surfaceChanged is restored: after a surfaceDestroyed the next surfaceChanged restores.
    void surface_restored();
    // Any thread (Android UI thread, before it destroys the surface): stops further presenting frames and
    // blocks until the render thread has finished those handed over and a restore in progress has given the window
    // to bgfx and Swappy, or the timeout expires.
    void request_surface_release();
    // Game thread, at safe points: honours a pending release request and retries a pending restore.
    void poll_surface();
#ifndef __ANDROID__
    // Host checks (tests/renderer_bgfx/surface_lifecycle_check.cpp) play Android's window in place of SDL's answers:
    // whether SDL holds a native window (not between surfaceDestroyed and surfaceCreated) and its size. Null: SDL's.
    struct HostWindow
    {
        std::atomic<bool> present{true};
        std::atomic<int> width{0}, height{0};
    };
    void set_host_window(const HostWindow *window)
    {
        host_window_ = window;
    }
#endif

    void begin_frame_if_needed();
    // Composites `game_color` to the surface, runs client UI hooks and presents.
    void present(bgfx::TextureHandle game_color, uint32_t game_width, uint32_t game_height);
    // The only place the game thread calls bgfx::frame(). A presenting frame is refused (false, bgfx::frame() not
    // called) when the surface is about to be destroyed; presentation is then suspended. A BGFX_FRAME_FLUSH frame
    // presents nothing and always runs: a read-back in progress completes, and the memory it writes stays valid.
    bool run_frame(uint32_t flags, uint32_t *frame_number = nullptr);

    uint64_t frame_index() const
    {
        return frame_.frame_index;
    }
    uint32_t last_frame() const
    {
        return last_frame_;
    } // bgfx::frame() number of the last presented frame
    // Counts bgfx::frame() calls (presents and read-backs): transient buffers live until the next one.
    uint32_t submitted_frames() const
    {
        return submitted_frames_;
    }
    const bgfx::Caps *caps() const
    {
        return caps_;
    }
    // Counts bgfx shutdowns: a handle created under another generation is gone (never destroy it).
    uint32_t backend_generation() const
    {
        return backend_generation_;
    }
    bool flip_y() const
    {
        return flip_y_;
    }
    // D3DTADDRESS_BORDER. OpenGL ES: GL_CLAMP_TO_BORDER (EXT/OES/NV_texture_border_clamp), which bgfx otherwise
    // turns into clamp-to-edge without telling. Vulkan: always.
    bool border_clamp() const
    {
        return border_clamp_;
    }
    // Any D3DSAMP_BORDERCOLOR. False on Vulkan without VK_EXT_custom_border_color: only transparent black, opaque
    // black and opaque white exist there (patches/bgfx-vk-builtin-border-colors.patch).
    bool border_colors() const
    {
        return border_colors_;
    }
    bgfx::UniformHandle shore_sampler() const
    {
        return shore_sampler_;
    }
    bgfx::UniformHandle sampler(uint32_t unit) const
    {
        return samplers_[unit];
    }
    // The stand-in of a texture whose GPU copy could not be made (storm/render/missing_texture.hpp), made at its
    // first use; gone with the device.
    bgfx::TextureHandle missing_texture();
    void set_missing_texture_look(render::MissingTextureLook look);
    render::MissingTextureLook missing_texture_look() const
    {
        return missing_look_;
    }
    void draw_fullscreen(uint16_t view, bgfx::TextureHandle texture, uint32_t sampler_flags, uint64_t state,
                         float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1);

    // FrameOwner
    void RegisterPipelineProgram(const char *vertex_shader, const char *fragment_shader, uint16_t program) override;
    void UnregisterPipelineProgram(uint16_t program) override;
    void AddClient(render::FrameClient *client, int order) override;
    void RemoveClient(render::FrameClient *client) override;
    // The system is low on memory: every client's FrameClient::OnLowMemory; their bytes.
    uint64_t release_client_memory();
    render::SurfaceMetrics Surface() const override
    {
        return surface_;
    }
    GameTarget CurrentGameTarget() const override
    {
        return game_target_;
    }
    void set_game_target(const GameTarget &target)
    {
        game_target_ = target;
    }
    bool DeviceReady() const override
    {
        return ready();
    }
    void RunBeforeComposite(uint16_t view_begin, uint16_t view_count) override;
    render::TextureId CreateTexture(const render::TextureDesc &desc, std::span<const std::byte> pixels) override;
    bool UpdateTexture(render::TextureId id, uint16_t x, uint16_t y, uint16_t width, uint16_t height,
                       std::span<const std::byte> pixels) override;
    void DestroyTexture(render::TextureId id) override;
    uint16_t BgfxTexture(render::TextureId id) const override;
    bool IsFormatSupported(render::PixelFormat format) const override;
    render::GamePicture AcquireGamePicture(std::string_view path) override;
    render::GamePicture QueryGamePicture(std::string_view path) override;
    void ReleaseGamePicture(std::string_view path) override;
    void set_picture_provider(render::GamePictureProvider *provider);

  private:
    // RunBeforeComposite of the frame being built: client views [begin, begin + count).
    uint16_t before_composite_begin_ = 0, before_composite_count_ = 0;
    struct Client
    {
        render::FrameClient *client;
        int order;
    };
    struct Picture
    {
        render::GamePicture picture;
        uint32_t refs = 0;
        uint32_t token = 0;
    };

  public:
    // A known picture drawn into a target and read back, before anything is presented on a backend that was just
    // chosen (Vulkan): shader modules, a pipeline, a texture upload, sampling, the target's orientation, the
    // read-back. False with `failure` set. Public for the host checks, which run it on every backend.
    bool backend_self_test(std::string *failure);

  private:
    bool start(SDL_Window *window, uint32_t width, uint32_t height, bool vsync); // null window: headless
    // bgfx::init on `type` for start(), up to the device's facts. `vulkan`: the probe's device for Vulkan. On
    // failure everything is torn down again and `failure` says why.
    bool start_backend(bgfx::RendererType::Enum type, const VulkanDevice *vulkan, uint32_t width, uint32_t height,
                       std::string *failure);
    // Undoes start_backend (and create_resources).
    void stop_backend();
    void create_resources();
    void try_restore();
    // The surface's native window and size as SDL (or a host check's HostWindow) reports them; false without a window.
    bool surface_window(void **nwh, void **ndt) const;
    void surface_window_size(int *width, int *height) const;
    bool read_density(); // true when it changed
    uint32_t reset_flags() const;
    // Render thread (bgfx::setRenderFrameDone): frame `frame` is rendered and presented.
    static void render_frame_done(uint32_t frame);
    // True when the render thread has finished every frame handed over, no restore holds a native window it read and
    // no bgfx::reset waits for a frame to apply it to the window; release_mutex_ held.
    bool render_idle() const
    {
        return !in_frame_ && !restoring_ && !reset_unapplied_ && (!frames_handed_ || done_frame_ == handed_frame_);
    }
    // Every bgfx::reset of the surface goes through here: the next frame the render thread runs applies it to the
    // window, a read-back's flush frame too, so until one did a surfaceDestroyed waits (render_idle). Refused (false,
    // nothing reset) once Android asked for the surface or while none is in use: Android destroys that window, and
    // the restore after the next surfaceChanged makes the reset. `new_window`: a restore (bgfx re-creates the EGL
    // surface); `window` receives the native window reset to.
    bool reset_surface(uint32_t width, uint32_t height, bool new_window, void **window = nullptr);
    // Waits for render_idle(); `lock` holds release_mutex_. False after `what` was logged as an error (3 s).
    bool wait_render_idle(std::unique_lock<std::mutex> &lock, const char *what);
    // Game thread, after presenting frame `number` was handed to the render thread: waits for the frame that
    // frame_overlap.hpp says (this one, or the one before). `game`: the game thread's work for the frame. Returns
    // the part of the time blocked for this frame (`blocked` in bgfx::frame() plus the wait here) that was not on
    // the frame's critical path, for the ADPF work clock.
    std::chrono::nanoseconds frame_gate(uint32_t number, std::chrono::nanoseconds game,
                                        std::chrono::nanoseconds blocked);

    SDL_Window *window_ = nullptr;
#ifndef __ANDROID__
    const HostWindow *host_window_ = nullptr;
#endif
    bool initialised_ = false;
    bool frame_open_ = false;
    bool restore_pending_ = false;
    bool hold_requested_ = false, picture_held_ = false;
    bgfx::TextureHandle presented_game_color_ = BGFX_INVALID_HANDLE;
    std::atomic<bool> restore_requested_{false};
    std::atomic<bool> density_refresh_requested_{false};
    bool surface_epoch_flag_ = false;
    bool restore_wait_logged_ = false;
    bool frame_aborted_ = false; // draws of an unfinished frame are still queued in bgfx
    std::atomic<bool> release_requested_{false};
    std::atomic<bool> surface_in_use_{false};
    // Guarded by release_mutex_; release_done_ is notified when any of them changes.
    bool in_frame_ = false;         // the game thread is inside bgfx::frame()
    bool restoring_ = false;        // try_restore holds a native window it read (until bgfx and Swappy have it)
    bool reset_unapplied_ = false;  // a bgfx::reset no frame handed to the render thread has applied yet
    uint64_t surface_destroys_ = 0; // request_surface_release calls (Android's surfaceDestroyed)
    uint64_t restore_destroys_ = 0; // surface_destroys_ when the pending restore was asked for
    bool frames_handed_ = false;    // handed_frame_ is a frame of this device
    uint32_t handed_frame_ = 0;     // number of the last frame bgfx::frame() handed to the render thread
    uint32_t done_frame_ = 0;       // number of the last frame the render thread finished
    bool render_info_read_ = false; // the render thread's first finished frame filled what follows
    int render_tid_ = 0;            // the render thread's id
    DeviceInfo render_gl_info_;     // OpenGL ES: the driver's strings, read on the render thread
    std::chrono::steady_clock::time_point hand_time_[4]{}; // when frame (number & 3) was given to bgfx::frame()
    std::chrono::steady_clock::time_point done_time_{};    // when done_frame_ was finished
    std::chrono::nanoseconds render_work_{0}; // render thread's time for done_frame_ without its present wait
    std::mutex release_mutex_;
    std::condition_variable release_done_;
    bool render_thread_ = true;         // requested
    bool render_thread_active_ = false; // this device runs bgfx's render thread
    bool gl_backend_ = false;           // the device has a GL context (OpenGL ES; not Vulkan, not headless)
    bool vulkan_backend_ = false;
    bool async_pipelines_ = true;
    DeviceInfo device_info_;
    render::Backend backend_request_ = render::Backend::Auto;
    std::filesystem::path backend_state_directory_;
    render::BackendChoice backend_choice_;
    std::optional<VulkanStartGuard> backend_guard_; // a Vulkan start not yet confirmed by presented frames
    std::optional<VulkanStartGuard> vulkan_record_; // the running Vulkan device's record, for vulkan_failed()
    std::mutex vulkan_record_mutex_;
    uint32_t backend_generation_ = 0;
    uint32_t backend_presented_ = 0; // presented frames of this device
    bool fail_self_test_ = false;    // render::FailRenderBackendSelfTest
    BonePalettes bone_palettes_;
    void (*before_frame_)() = nullptr;
    bool flip_y_ = false;
    bool border_clamp_ = false;
    bool border_colors_ = false;
    const char *timer_queries_ = "none (no GL context)";
    bool vsync_ = true;
    const bgfx::Caps *caps_ = nullptr;
    render::SurfaceMetrics surface_;
    render::FrameContext frame_;
    std::vector<Client> clients_;
    bgfx::ProgramHandle blit_program_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle samplers_[kSamplerUnits] = {};
    bgfx::UniformHandle shore_sampler_ = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle missing_texture_ = BGFX_INVALID_HANDLE;
    render::MissingTextureLook missing_look_ = render::MissingTextureLook::Loud;
    bgfx::VertexLayout blit_layout_;
    bgfx::VertexBufferHandle blit_vertices_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle blit_uv_ = BGFX_INVALID_HANDLE;
    std::unordered_map<std::string, Picture> pictures_;
    render::GamePictureProvider *picture_provider_ = nullptr;
    GameTarget game_target_;
    uint32_t last_frame_ = 0;
    uint32_t submitted_frames_ = 0;
    std::chrono::steady_clock::duration frame_blocked_{}; // the last bgfx::frame() call, wall time
    FrameOverlap overlap_;
    int overlap_mode_ = -1;
    bool overlap_logged_ = false;                      // the first choice of this device is in the log
    std::chrono::steady_clock::time_point gate_end_{}; // the game thread's work for the next frame starts here
};

struct Device final : Object
{
    Device(SDL_Window *window, const D3DPRESENT_PARAMETERS &params);
    ~Device() override;

    // ---- the D3D9-shaped device API Renderer drives ----
    HRESULT TestCooperativeLevel()
    {
        return D3D_OK;
    }
    HRESULT GetDeviceCaps(D3DCAPS9 *caps);
    HRESULT GetDirect3D(Direct3D **d3d);
    HRESULT Reset(D3DPRESENT_PARAMETERS *params);
    // The view changed size: the back buffer (and the scene stores behind it) is made again at the
    // new size and bound as render target; every other state and resource stays as it is. Between
    // frames only.
    HRESULT ResizeBackBuffer(uint32_t width, uint32_t height);
    HRESULT Present();
    HRESULT GetBackBuffer(UINT, UINT, D3DBACKBUFFER_TYPE, Surface **surface);
    HRESULT CreateTexture(UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool,
                          Texture2D **texture, HANDLE *);
    HRESULT CreateVolumeTexture(UINT width, UINT height, UINT depth, UINT levels, DWORD usage, D3DFORMAT format,
                                D3DPOOL pool, VolumeTexture **texture, HANDLE *);
    HRESULT CreateCubeTexture(UINT edge, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool,
                              CubeTexture **texture, HANDLE *);
    HRESULT CreateVertexBuffer(UINT length, DWORD usage, DWORD fvf, D3DPOOL pool, VertexBuffer **buffer, HANDLE *);
    HRESULT CreateIndexBuffer(UINT length, DWORD usage, D3DFORMAT format, D3DPOOL pool, IndexBuffer **buffer, HANDLE *);
    HRESULT CreateRenderTarget(UINT width, UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE, DWORD, BOOL,
                               Surface **surface, HANDLE *);
    HRESULT CreateDepthStencilSurface(UINT width, UINT height, D3DFORMAT format, D3DMULTISAMPLE_TYPE, DWORD, BOOL,
                                      Surface **surface, HANDLE *);
    HRESULT CreateOffscreenPlainSurface(UINT width, UINT height, D3DFORMAT format, D3DPOOL pool, Surface **surface,
                                        HANDLE *);
    HRESULT UpdateSurface(Surface *src, const RECT *src_rect, Surface *dst, const POINT *dst_point);
    HRESULT GetRenderTargetData(Surface *target, Surface *dest);
    // `opaque`: the destination gets the source's colour and alpha 1 (a frame copy: a scene target's alpha is not a
    // picture's).
    HRESULT StretchRect(Surface *src, const RECT *src_rect, Surface *dst, const RECT *dst_rect,
                        D3DTEXTUREFILTERTYPE filter, bool opaque = false);
    HRESULT SetRenderTarget(DWORD index, Surface *surface);
    HRESULT GetRenderTarget(DWORD index, Surface **surface);
    HRESULT SetDepthStencilSurface(Surface *surface);
    HRESULT GetDepthStencilSurface(Surface **surface);
    HRESULT BeginScene();
    HRESULT EndScene()
    {
        return D3D_OK;
    }
    HRESULT Clear(DWORD count, const D3DRECT *rects, DWORD flags, D3DCOLOR color, float z, DWORD stencil);
    HRESULT SetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX *matrix);
    HRESULT GetTransform(D3DTRANSFORMSTATETYPE state, D3DMATRIX *matrix);
    HRESULT SetViewport(const D3DVIEWPORT9 *viewport);
    HRESULT GetViewport(D3DVIEWPORT9 *viewport);
    HRESULT SetMaterial(const D3DMATERIAL9 *material);
    HRESULT GetMaterial(D3DMATERIAL9 *material);
    HRESULT SetLight(DWORD index, const D3DLIGHT9 *light);
    HRESULT GetLight(DWORD index, D3DLIGHT9 *light);
    HRESULT LightEnable(DWORD index, BOOL enable);
    HRESULT GetLightEnable(DWORD index, BOOL *enable);
    HRESULT SetClipPlane(DWORD index, const float *plane);
    HRESULT SetRenderState(D3DRENDERSTATETYPE state, DWORD value);
    HRESULT GetRenderState(D3DRENDERSTATETYPE state, DWORD *value);
    HRESULT CreateStateBlock(D3DSTATEBLOCKTYPE type, StateBlock **block);
    HRESULT GetTexture(DWORD stage, BaseTexture **texture);
    HRESULT SetTexture(DWORD stage, BaseTexture *texture);
    HRESULT GetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD *value);
    HRESULT SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value);
    HRESULT GetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD *value);
    HRESULT SetSamplerState(DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD value);
    HRESULT SetScissorRect(const RECT *rect);
    HRESULT GetScissorRect(RECT *rect);
    HRESULT DrawPrimitive(D3DPRIMITIVETYPE type, UINT start_vertex, UINT primitive_count);
    HRESULT DrawIndexedPrimitive(D3DPRIMITIVETYPE type, INT base_vertex, UINT min_index, UINT vertex_count,
                                 UINT start_index, UINT primitive_count);
    HRESULT DrawPrimitiveUP(D3DPRIMITIVETYPE type, UINT primitive_count, const void *data, UINT stride);
    HRESULT DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE type, UINT min_index, UINT vertex_count, UINT primitive_count,
                                   const void *index_data, D3DFORMAT index_format, const void *data, UINT stride);
    HRESULT CreateVertexDeclaration(const D3DVERTEXELEMENT9 *elements, VertexDeclaration **decl);
    HRESULT SetVertexDeclaration(VertexDeclaration *decl);
    HRESULT GetVertexDeclaration(VertexDeclaration **decl);
    HRESULT SetFVF(DWORD fvf);
    HRESULT GetFVF(DWORD *fvf);
    HRESULT CreateVertexShader(const DWORD *function, VertexShader **shader);
    HRESULT SetVertexShader(VertexShader *shader);
    HRESULT GetVertexShader(VertexShader **shader);
    HRESULT SetVertexShaderConstantF(UINT start, const float *data, UINT count);
    HRESULT GetVertexShaderConstantF(UINT start, float *data, UINT count);
    HRESULT SetStreamSource(UINT stream, VertexBuffer *buffer, UINT offset, UINT stride);
    HRESULT GetStreamSource(UINT stream, VertexBuffer **buffer, UINT *offset, UINT *stride);
    HRESULT SetIndices(IndexBuffer *buffer);
    HRESULT GetIndices(IndexBuffer **buffer);
    HRESULT CreatePixelShader(const DWORD *function, PixelShader **shader);
    HRESULT SetPixelShader(PixelShader *shader);
    HRESULT GetPixelShader(PixelShader **shader);
    HRESULT SetPixelShaderConstantF(UINT start, const float *data, UINT count);
    HRESULT GetPixelShaderConstantF(UINT start, float *data, UINT count);

    // ---- internals ----
    struct DrawCall
    {
        D3DPRIMITIVETYPE type{};
        uint32_t primitive_count = 0;
        bool indexed = false;
        int32_t base_vertex = 0;
        uint32_t min_index = 0; // indexed: D3D MinVertexIndex / NumVertices (the vertices the indices reach)
        uint32_t index_vertex_count = 0;
        uint32_t start_vertex = 0; // non-indexed
        uint32_t start_index = 0;
        const uint8_t *up_vertices = nullptr;
        uint32_t up_stride = 0;
        const void *up_indices = nullptr;
        bool up_index32 = false;
        uint32_t up_vertex_count = 0;
    };
    // The D3D draw calls end here: the colour draw and the shadow volumes' caster entry (draw.cpp).
    HRESULT issue(const DrawCall &call);
    bool draw(const DrawCall &call, const LayoutInfo &layout, uint32_t element_count);
    // The steps of draw().
    struct DrawProgram
    {
        bool vs_port = false, ps_port = false;
        bool opaque = false; // the fragment shader is an opaque twin: it discards nothing
        uint32_t vs_id = 0;
        bgfx::ProgramHandle handle = BGFX_INVALID_HANDLE;
        bool specialised = false; // a specialised program of the draw's stage setup (shaders/ff_programs.cmake)
    };
    // The town's light ratio a draw binds and what bind_textures() shares with its stages (draw.cpp).
    struct TownRatioBind;
    struct TextureBinds;
    struct DrawStateBits
    {
        uint64_t bits = 0;
        bool stencil = false;
        uint32_t fstencil = 0;
        uint32_t factor = 0;
        bool opaque_coverage = false;
        bool may_wait = false; // STORM_STATE_PIPELINE_MAY_WAIT was set with the state
        // The draw's depth pre-pass copy lays its depth, cut by its alpha: the colour draw, which can discard, only
        // tests it, so the test runs before its shader. What the copy needs for it (FfDraw::cut, the reference set).
        std::optional<std::array<float, 12>> cut;
        std::optional<std::array<uint16_t, 4>> scissor; // x, y, width, height as set
    };
    void begin_draw(const LayoutInfo &layout);
    bool choose_program(const DrawCall &call, const LayoutInfo &layout, uint32_t element_count,
                        effects::Lighting &fx_lighting, effects::FfDraw &fx_draw, DrawProgram &chosen);
    float draw_distance(TextureBinds &d);
    bool bind_textures(const DrawCall &call, const LayoutInfo &layout, uint32_t element_count, uint16_t view_id,
                       bool ps_port, effects::Lighting &fx_lighting, effects::FfDraw &fx_draw);
    void observe_generation(TexStore &store, TextureBinds &binds);
    void bind_stage_texture(uint32_t stage, TexStore &stage_store, TextureBinds &binds, effects::Lighting &fx_lighting,
                            effects::FfDraw &fx_draw);
    void bind_town_ratio(const TownRatioBind &town, bool ps_port, effects::Lighting &fx_lighting);
    DrawStateBits set_draw_state(const LayoutInfo &layout, D3DPRIMITIVETYPE effective, uint64_t fx_state);
    // The second pictures of the scene (effects/scene_copy.hpp) the colour draw about to be made is copied into: the
    // sea's mirror and what lies under the sea.
    struct SceneCopies
    {
        bool mirror = false, underlay = false;
    };
    // `sway`: the lit draw's u_fxSway (Lighting::bind_sway), which its depth pre-pass copy needs as well.
    bool submit_draw(uint16_t view_id, bgfx::ProgramHandle handle, const LayoutInfo &layout, bool vs_port,
                     const DrawStateBits &state, bgfx::ProgramHandle prepass, bool split_after,
                     bgfx::ProgramHandle velocity, const std::array<std::array<float, 4>, 4> *sway,
                     SceneCopies scene_copies);
    // The pictures that take the draw, and its copy in one, submitted right after the colour draw (`keep`: its bindings
    // stay for another).
    SceneCopies scene_copies(const DrawCall &call, const LayoutInfo &layout, uint32_t element_count,
                             const DrawProgram &program);
    void submit_scene_copy(const effects::SceneCopy &copy, bgfx::ProgramHandle handle, bool keep);
    // Temporal anti-aliasing (effects/temporal.hpp): the program of a moving draw's velocity copy, invalid when the
    // draw has none, and its submission into the motion vectors' copy view.
    bgfx::ProgramHandle velocity_program(const DrawCall &call, const LayoutInfo &layout, const DrawProgram &program,
                                         uint64_t bits);
    void submit_velocity(bgfx::ProgramHandle handle, const DrawStateBits &state, bool keep,
                         const std::array<std::array<float, 4>, 4> *sway);
    // The clip fix-up of the last draw, with its jitter and without (apply_ff_uniforms), for its velocity copy.
    fx::RowMatrix draw_fix_jittered{}, draw_fix{};
    // The depth pre-pass (README, "Depth pre-pass"): the program of the draw's depth-only copy, invalid when the draw
    // has none, and its submission after the colour copy's.
    bgfx::ProgramHandle prepass_program(const DrawCall &call, const LayoutInfo &layout, const effects::FfDraw &fx_draw,
                                        const DrawProgram &program, DrawStateBits &state, bool &split_after);
    // The fragment shader of the depth-only copy of a draw of these state bits (the device's, with `stencil`),
    // UINT32_MAX: it gets none. `cut`: DrawStateBits::cut.
    uint32_t prepass_partner(const DrawCall &call, const LayoutInfo &layout, const effects::FfDraw &fx_draw,
                             const DrawProgram &program, uint64_t bits, bool stencil,
                             std::optional<std::array<float, 12>> *cut = nullptr) const;
    // The draw's state bits before its view is chosen; false where no pre-pass applies (off, no depth, not the scene).
    bool prepass_scene_bits(const DrawCall &call, uint64_t fx_state, uint64_t &bits, bool &stencil);
    // The draw, about to be submitted, will get a depth-only copy.
    bool prepass_copied(const DrawCall &call, const LayoutInfo &layout, const DrawProgram &program,
                        const effects::FfDraw &fx_draw);
    // The draw writes depth without replacing the colour: no copy of a later draw may join its pair.
    bool prepass_see_through(const DrawCall &call, const LayoutInfo &layout, uint32_t element_count, uint64_t fx_state);
    // The draw's blending, if any, leaves only its own colour (an alpha of 1 everywhere with source-alpha blending).
    bool blend_replaces(const DrawCall &call, const LayoutInfo &layout, uint32_t element_count);
    void submit_prepass(bgfx::ProgramHandle handle, const DrawStateBits &state, bool keep,
                        const std::array<std::array<float, 4>, 4> *sway);
    // Opens the current view's twin for its first pre copy and moves the view's clear there. False: no view left.
    bool open_prepass_view();
    void draw_caster(const DrawCall &call, const LayoutInfo &layout, uint32_t element_count, bool offscreen);
    // The last colour draw's submit ended: its caster entry's time starts there (perf_stats.hpp shim_*_ms).
    std::chrono::steady_clock::time_point submitted_{};
    bool bind_geometry(const DrawCall &call, const LayoutInfo &layout, uint32_t element_count);
    // The steps of bind_geometry() (draw.cpp).
    struct GeometryBind;
    bool geometry_indices(const DrawCall &call, uint32_t element_count, GeometryBind &g);
    bool geometry_range(const DrawCall &call, const LayoutInfo &layout, uint32_t element_count, uint32_t bgfx_frame,
                        GeometryBind &g);
    bool bind_transient_vertices(const DrawCall &call, const LayoutInfo &layout, const GeometryBind &g);
    void bind_vertex_buffers(const DrawCall &call, const LayoutInfo &layout, const GeometryBind &g,
                             uint32_t bgfx_frame);
    bool bind_indices(const DrawCall &call, uint32_t element_count, uint32_t bgfx_frame, const GeometryBind &g);
    bool bind_palette();
    bool bind_vertex_texture(uint32_t vs_id);
    // The instanced variant of a vertex shader for `instances` (instances.cpp), UINT32_MAX if none.
    uint32_t instanced_variant(uint32_t vs_id) const;
    // Last before the submit, like bind_palette(): the instance data and the variant's uniforms. False: skipped.
    bool bind_instances(uint32_t primitive_count);
    // The uniforms the instanced vertex shaders place the records by.
    void set_instance_uniforms();
    // The vertices the draw reaches (D3D's MinVertexIndex / NumVertices for indexed draws) in its vertex buffer's CPU
    // copy or its user pointer: false when they cannot be read.
    bool draw_vertices(const DrawCall &call, const LayoutInfo &layout, uint32_t element_count, const uint8_t *&data,
                       uint32_t &stride, uint32_t &count);
    // Whether the alpha test of the draw can discard a pixel: false when it is off or when the stages' alpha is 1
    // everywhere (fully opaque textures, vertex or material alpha and texture factor of 1).
    bool alpha_test_discards(const DrawCall &call, const LayoutInfo &layout, uint32_t element_count);
    // The fixed-function stages' alpha is 1 everywhere (fully opaque textures, vertex or material alpha and texture
    // factor of 1); false when it cannot be told (a shader port, an operation not followed).
    bool alpha_is_one(const DrawCall &call, const LayoutInfo &layout, uint32_t element_count);
    // The smallest vertex colour alpha (COLOR0, 0..255) of the vertices the draw reaches; -1 when it cannot be read.
    int vertex_alpha(const DrawCall &call, const LayoutInfo &layout, uint32_t element_count);
    // Object-space bounding sphere of the vertices a draw reaches (stream 0 positions), and the half sizes of their box
    // round the same centre; false when unknown.
    bool draw_bounds(const DrawCall &call, const LayoutInfo &layout, uint32_t element_count, glm::vec3 &center,
                     float &radius, glm::vec3 *half = nullptr);
    void skip_draw(const char *reason);
    // sync() of a texture a draw samples; a 3D scene draw's (`scene`) under the in-play realize budget
    // (realize_budget.hpp). False: it has no GPU copy and its making waits for a later frame; the caller leaves the
    // draw out.
    bool sync_sampled(TexStore &store, bool scene);
    const LayoutInfo *current_layout();
    const LayoutInfo *fvf_layout(DWORD fvf, uint32_t stride);
    const LayoutInfo *build_decl_layout(VertexDeclaration &decl);
    uint16_t ensure_view();
    uint16_t new_view();
    // The view a frame's passes go to once it has used all its views: a 1x1 target nobody reads.
    uint16_t sink_view();
    bgfx::FrameBufferHandle framebuffer(TexStore *color, uint32_t face, uint32_t level, TexStore *depth);
    // Clears a render target that has never been written, before its first use.
    void clear_if_new(TexStore *store);
    // The single-sample depth a `width` x `height` single-sample target is drawn with instead of the multisampled
    // back depth (single_depth, made or grown here).
    TexStore *stand_in_depth(uint32_t width, uint32_t height);
    void drop_framebuffers(); // all of them: made for the old back buffer among others
    void purge_framebuffers(bgfx::TextureHandle texture);
    // The steps of apply_ff_uniforms.
    uint32_t apply_ff_lights(const effects::FfDraw &fx);
    void apply_ff_texture_coords(const LayoutInfo &layout);
    // The fixed-function stages of the current state (none under a pixel shader port), read by the program choice and
    // the stage uniforms.
    FfStages ff_stages(const LayoutInfo &layout, bool point_sprite, bool ps_port) const;
    void apply_ff_fragment(bool ps_port, bool specialised, uint32_t fog_mode, bool fog_from_clip_depth,
                           const std::array<float, 3> &aerial_fog, bool aerial_port);
    void apply_ff_uniforms(const LayoutInfo &layout, bool vs_port, bool ps_port, bool specialised,
                           const effects::FfDraw &fx, bool point_draw);
    uint64_t render_state_bits(D3DPRIMITIVETYPE type, bool *stencil, uint32_t *fstencil);
    uint32_t sampler_flags(uint32_t stage, const TexStore &store) const;
    void set_default_state();
    void bind_state_refs(const DeviceState &next);
    void create_backbuffer(uint32_t width, uint32_t height);
    // The game picture's colour/depth stores for the current effects state (MSAA), kept inside the Surfaces the
    // engine holds (GetBackBuffer / GetRenderTarget results stay valid).
    void create_scene_stores(uint32_t width, uint32_t height);
    // fx internal scene height (fx::RenderScale(RendererState::render_height, display) < 1): a 3D frame draws into the
    // internal-size scene stores (enter_scaled_picture, at the start of a frame after a 3D frame); at the scene
    // boundary the post chain upscales the scene onto the display-size picture, which the interfaces then draw on
    // (leave_scaled_picture: `copy` the internal picture up when no post chain ran, e.g. an interface before any 3D;
    // `depth_kept`: the display-size depth was given the scene's, not cleared).
    void enter_scaled_picture();
    void leave_scaled_picture(bool copy, bool depth_kept = false);
    // Store pixels per game-addressed pixel of the current render target (1 except on the scaled scene stores).
    std::array<float, 2> target_scale() const;
    // Graphics effects (src/effects): the 3D scene of this frame is complete; runs the post chain on it and
    // makes its output the game picture the interface is drawn on. Once per presented frame.
    void scene_complete();
    // The post chain alone, over the finished scene.
    void process_scene();
    void end_world();
    // After the post chain: the processed picture (the parked display-size one when `scaled`, else post_color) becomes
    // the game picture the interface is drawn on.
    void use_processed_picture(bool scaled);
    // Graphics effects (src/effects/world.cpp): the view for an fx draw on the current render target, in submission
    // order; `fresh` opens a new one. Marked as drawn into; the shim re-sends its sticky uniforms afterwards.
    uint16_t effects_view(bool fresh);
    // u_fxSceneOut (fx_scene_out.sh) for a draw into the current target: x the scene's exposure while the target is the
    // scene of a game lit by its hours, else 0; y 1 until the scene is complete where the game's camera then takes it
    // (the scene and the reflections drawn for it hold its light in the camera's range).
    std::array<float, 4> scene_out() const;
    // The current blend adds to a scene in the camera's range, where it is a screen (fx_scene_out.sh fxSceneAdded).
    bool screens_scene() const;
    // Graphics effects: a view for a pass into a target of the effects' own (the pass sets the frame buffer), in
    // submission order, scheduled by what it writes and reads (bgfx texture ids, ViewSchedule): it runs ahead of the
    // scene when the scene drew nothing it reads. The game's next draw opens a view of its own.
    uint16_t effects_target_view(const char *name, std::initializer_list<uint16_t> writes,
                                 std::initializer_list<uint16_t> reads);
    // Graphics effects: a view of its own beside the game's current one (which stays open), into a target of the
    // effects that only `writes` names: Target lane (ViewSchedule). UINT16_MAX when the budget is spent (logged).
    uint16_t side_view(const char *name, uint16_t writes);
    // Graphics effects: a view of its own after the scene's views, into a target of the effects that only `writes`
    // names: Post lane. It declares no read of the scene's targets: that would make the scene's later views wait for
    // it; the lane alone runs it after them.
    uint16_t after_scene_view(const char *name, uint16_t writes);
    // Graphics effects: the draw about to be submitted samples `texture` (drawn by an effects target view).
    void note_read(bgfx::TextureHandle texture);
    // A view for a bgfx::blit out of `source` into a read-back texture (Target lane, ViewSchedule).
    uint16_t blit_view(bgfx::TextureHandle source);
    static Device *current; // the one device (effects hooks reach it through the public render API)
    // The next draws are one level of a mesh LOD cross-fade (render::SetEffectsLodFade): `progress` 0..1 of it, the
    // level coming in or going out; progress < 0: none. Such a draw keeps its discarding shader (ff_finish.sh).
    void set_lod_fade(float progress, bool incoming)
    {
        lod_fade_[0] = progress * 512.0f;
        lod_fade_[1] = incoming ? 1.0f : 0.0f;
        lod_fade_[2] = progress >= 0.0f ? 1.0f : 0.0f;
    }
    bgfx::ProgramHandle program(uint32_t vs_id, uint32_t fs_id);
    // Creates program(vs_id, fs_id) unless it exists, within `budget` (reduced when one is created): the effects
    // prepare the programs of new settings ahead of their first draw. False when the budget is spent.
    bool prepare_program(uint32_t vs_id, uint32_t fs_id, int &budget);
    // The depth pre-pass's programs, as prepare_program: false when the budget ran out.
    bool prepare_prepass_programs(int &budget);
    // The velocity copies' programs (temporal anti-aliasing), as prepare_program.
    bool prepare_velocity_programs(int &budget);

    SDL_Window *window = nullptr;
    D3DPRESENT_PARAMETERS params{};
    DeviceState s;
    // The instances of the draws that follow (render::SetEffectsInstances); null: each draw is drawn once.
    const render::EffectsInstances *instances = nullptr;
    // The draw being prepared has an alpha test that can discard (choose_program, alpha_test_discards): false also
    // when the test is on but the alpha it tests cannot fall below its reference.
    bool draw_alpha_test = false;
    // The stages of the draw being prepared (ff_stages() at choose_program).
    FfStages draw_stages;
    std::vector<Light> lights;
    Surface *back_color = nullptr, *back_depth = nullptr; // owned references
    Surface *rt = nullptr, *ds = nullptr;                 // owned references
    // Effects: the second game picture the post chain writes (swapped with back_color's store at the scene
    // boundary), and a single-sample depth for other render targets while the scene target is multisampled.
    TexStorePtr post_color, single_depth;
    // fx render scale: the internal-size scene colour + depth, and the display-size stores parked while they draw.
    TexStorePtr scaled_color, scaled_depth, held_color, held_depth;
    // The picture presented again while a pause menu holds the game (render::HoldGamePicture).
    TexStorePtr paused_picture;
    uint32_t frame_surface_generation = 0; // the surface generation when the previous frame was presented
    bool backbuffer_recreated = false;     // create_backbuffer ran since the previous Present
    // A small copy of the presented scene every kFrameCopySeconds, read back without waiting (Present): what
    // GetRenderTargetData returns for the game's back buffer while there is no surface (a save made as the app goes
    // to the background: its thumbnail), as the read-back would without a surface to render on.
    struct FrameCopy
    {
        TexStorePtr target; // up to kFrameCopyWidth wide, the frame's aspect
        bgfx::TextureHandle staging = BGFX_INVALID_HANDLE;
        std::vector<uint8_t> reading, pixels; // RGBA8: the read in flight, the last one finished
        uint32_t width = 0, height = 0, ready_frame = 0;
        uint32_t scene_frame = 0; // a bgfx frame number not later than the frame the copied scene was drawn in
        bool pending = false;
        std::chrono::steady_clock::time_point taken{}, finished{};
    } frame_copy;
    void copy_frame(const TexStorePtr &shown, bool scene);
    bool read_frame_copy(Surface *to);
    void keep_paused_picture();
    void release_paused_picture();
    bool scaled_next = false;      // the next frame starts on the scaled stores (this one had a 3D scene)
    bool held_depth_clear = false; // the display-size depth returned from parking is cleared in its next view
    uint16_t view_clear_bits = 0;  // clear bits new_view() gave the current view (Clear keeps them)
    // The current view's clear as last set (new_view, Clear): scene_complete adds discard flags without changing it.
    uint16_t view_clear_set = 0;
    uint32_t view_clear_rgba = 0;
    uint32_t scene_clear_rgba = 0; // the colour the game last cleared the scene to
    float view_clear_z = 1.0f;
    uint8_t view_clear_stencil = 0;
    TexStore *view_color = nullptr;                        // the current view's colour target
    TexStore *view_depth = nullptr;                        // ... and its depth (null: none)
    std::array<uint16_t, 4> view_rect{};                   // the current view's rect (x, y, w, h), as new_view() set it
    std::array<float, 2> view_depth_range{0.0f, 1.0f};     // ... its depth range
    bgfx::FrameBufferHandle view_fb = BGFX_INVALID_HANDLE; // ... and its frame buffer
    bool scaled_copy_logged = false;
    bool depth_resolve_logged = false;
    std::array<uint32_t, 3> scene_size_logged{}; // scene width, height and internal height last logged
    bool world_done = false;      // the world of this presented frame ended: an interface or the post chain came
    bool scene_done = false;      // the post chain ran (or was not needed) in this presented frame
    bool scene_drawn = false;     // a perspective draw reached the game picture in this presented frame
    bool interface_drawn = false; // an interface announced itself (MakePostProcess) in this presented frame
    bool post_view_logged = false;
    bool interface_first_logged = false;
    bool world_anisotropy = false; // fx::RendererState::max_anisotropy > 1, fixed when the device is created
    // D3DSAMP_BORDERCOLOR values in bgfx palette entries (BGFX_SAMPLER_BORDER_COLOR), allocated on first use.
    mutable std::vector<DWORD> border_colors;
    uint32_t border_color_index(DWORD color) const;
    float lod_fade_[4] = {}; // set_lod_fade: x progress 0..512, y incoming, z on
    D3DMATRIX scene_proj{};  // projection of the last perspective draw into the game picture
    uint16_t view = 0;
    // The current view's depth pre-pass twin, run right before it on the same frame buffer (UINT16_MAX: none), and
    // the position uniforms its draws last sent: the twin runs before every draw of its view.
    uint16_t prepass_view = UINT16_MAX;
    std::vector<float> prepass_proj, prepass_vs;
    uint16_t views_used = 0;
    // What every game view of the bgfx frame writes and reads, and the execution order made of it (apply_view_order,
    // before every bgfx::frame()).
    ViewSchedule schedule{render::kGameViewBegin};
    std::vector<uint16_t> view_order;
    uint16_t views_ordered = 0; // the game views whose order bgfx has from the last apply_view_order
    ViewSchedule::Lane lane_of(const TexStore &color) const;
    // Names a game view by its lane and target (the effects profile's gpu_views and scene passes): "scene" (the game
    // picture before the scene boundary), "picture" (the processed one) or "target", with its size.
    void name_view(uint16_t id, const TexStore &color, uint32_t face, uint32_t level, bool depth,
                   char (&name)[48]) const;
    // Before bgfx::frame(): `frame_end` at the end of the game's frame, false at a read-back's flush in its middle.
    void apply_view_order(bool frame_end);
    // The display-size depth came back from parking in this frame (leave_scaled_picture): nothing needs it after its
    // last view (apply_view_order invalidates it there; the next frame clears it before use).
    bool display_depth_parked = false;
    bool view_dirty = true;
    bool view_has_content = false;
    bool pair_see_through = false; // the current view drew a prepass_see_through draw
    bool view_overflow_logged = false;
    // The game views a frame may open: all but the last, the sink of the passes beyond them (sink_view). A check
    // lowers it to reach that path in a small frame.
    static constexpr uint16_t kViewBudget = render::kGameViewEnd - 1 - render::kGameViewBegin;
    uint16_t view_budget = kViewBudget;
    uint32_t views_refused = 0;          // passes of this frame that found no view (their draws went to the sink)
    uint32_t views_refused_reported = 0; // the most a frame has refused so far (logged)
    bgfx::FrameBufferHandle sink_fb = BGFX_INVALID_HANDLE;
    bool prepass_overflow_logged = false;

    struct FbKey
    {
        uint16_t color, depth;
        uint8_t face, level;
        bool operator<(const FbKey &o) const
        {
            return std::tie(color, depth, face, level) < std::tie(o.color, o.depth, o.face, o.level);
        }
    };
    std::map<FbKey, bgfx::FrameBufferHandle> framebuffers;
    std::unordered_map<uint64_t, std::unique_ptr<LayoutInfo>> fvf_layouts;
    std::unordered_map<uint64_t, bgfx::ProgramHandle> programs;  // by program_key()
    std::vector<bgfx::ShaderHandle> shaders;                     // index = shader id
    std::unordered_map<uint32_t, bool> vertex_sampler_declared_; // bind_vertex_texture: per vertex shader id

    // uniform handles + last value sent (uniforms are sticky in submission order)
    struct Uniform
    {
        bgfx::UniformHandle handle = BGFX_INVALID_HANDLE;
        std::vector<float> last;
        uint16_t count = 1;
        bool sent = false;
    };
    enum UniformId
    {
        U_PROJ,
        U_VS,
        U_CLIP,
        U_MATERIAL,
        U_AMBIENT,
        U_LIGHTPOS,
        U_LIGHTDIR,
        U_LIGHTDIFFUSE,
        U_LIGHTAMBIENT,
        U_LIGHTSPECULAR,
        U_LIGHTATT,
        U_TEXCFG,
        U_TEXMTX,
        U_STAGE,
        U_FADE,
        U_FS,
        U_LOD_FADE,
        U_TOWN_RATIO,
        U_VSC,
        U_PSC,
        U_BEM,
        U_DEPTHBIAS,
        U_SCENE_OUT,
        U_CUT,
        U_COUNT
    };
    Uniform uniforms[U_COUNT];
    void set_uniform(UniformId id, const float *data, uint16_t count);
    void invalidate_uniforms();

    // What the previous draw of the frame submitted, for the change counters (perf_stats.hpp).
    struct LastDraw
    {
        uint16_t program = UINT16_MAX;
        uint64_t state = UINT64_MAX;
        uint32_t stencil = UINT32_MAX, factor = UINT32_MAX;
        uint16_t texture[kSamplerUnits];
        uint32_t sampler[kSamplerUnits];
        LastDraw()
        {
            std::fill(std::begin(texture), std::end(texture), UINT16_MAX);
            std::fill(std::begin(sampler), std::end(sampler), UINT32_MAX);
        }
    };
    LastDraw last_draw;
    // This draw's share of each stage's previous texture while it fades (texture_fade.hpp; u_ffStage [3i+2].z - 1).
    float stage_fade_[kFfStages] = {};
    // This draw's town light ratio (effects/town_light.hpp, ff_fragment.sh u_ffTownRatio): the lightmap's stage (-1:
    // none), the unit the ratio map is bound at, its weight, 0.
    float town_ratio_[4] = {-1.0f, 0.0f, 0.0f, 0.0f};

    // Vertex ranges of buffers written in this frame that are already in transient memory: later
    // draws of the same (or a contained) range bind the copy instead of copying again. Valid until
    // the next bgfx::frame(); a new Lock of the buffer (write_serial) or its release invalidates them.
    struct TransientRange
    {
        uint32_t bgfx_frame;
        const VertexBuffer *vb;
        uint32_t serial;
        uint16_t layout;
        uint32_t stride;
        size_t begin, bytes; // in the buffer's shadow copy
        bgfx::TransientVertexBuffer tvb;
    };
    std::vector<TransientRange> transient_ranges;
    void forget_transient(const VertexBuffer *vb);
    // The GPU copy of a buffer drawn from its own storage (not as transient data): see draw.cpp.
    void upload_buffer(VertexBuffer &vb, const bgfx::VertexLayout &layout);
    void upload_buffer(IndexBuffer &ib, bool index32);
    bool uniforms_changed = false; // a uniform was set since the previous submit
};

// A character draw's colour test (u_fxSkinTone) at the stage-0 albedo it binds, the store's own or its ×2 (`upscaled`):
// the reference was made before the replacement was chosen. The other stages' textures leave it.
void SetSkinToneSampling(std::array<float, 8> &skin_tone, uint32_t stage, const TexStore &store, bool upscaled);
uint32_t shader_id_by_name(const char *name);
// The same without the log for a name the shim has none of (a recorded pipeline of a program made elsewhere).
uint32_t find_shader_by_name(const char *name);
bgfx::ShaderHandle create_embedded_shader(uint32_t id);
// The FF_OPAQUE twin (no discard: early depth stays on) of a fixed-function fragment shader, UINT32_MAX if none.
uint32_t opaque_twin(uint32_t fs_id);
uint32_t embedded_shader_count();
// The depth pre-pass's fragment shader for a vertex shader (draw.cpp), UINT32_MAX if it has none (the skinned ones,
// the ports): its draws get no copy.
uint32_t depth_only_partner(uint32_t vs_id);
// The same for a draw cut by its alpha (DrawStateBits::cut): the instanced vertex shaders have one.
uint32_t depth_cut_partner(uint32_t vs_id);
// The velocity copy's fragment shader for a vertex shader (draw.cpp), UINT32_MAX if it has none (the ports, the
// instanced ones): its draws keep the camera's motion.
uint32_t velocity_partner(uint32_t vs_id);

} // namespace storm::shim
