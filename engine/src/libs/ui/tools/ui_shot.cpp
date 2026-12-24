// Headless capture of a UI document for design checks, without a device:
//
//   storm_ui_shot --pack DIR --doc gallery/buttons.rml --size 915x412 --density 2 --out shot.png
//                 [--game-root DIR] [--safe L,T,R,B] [--script "down 1 120 80; wait 0.5; shot held.png; up 1 120 80"]
//                 [--views N] [--fixture DIR (the fixture game the scripts attach over: tests/ui_scripts/game-cl)]
//                 [--language german] [--display <interface scale>,<HUD button opacity>,<left-handed 0|1>]
//   script commands: down|move|up <pointer> <x> <y>, wait <s>, shot <png>, toast <text>,
//   message <target|-> <text> (a game log line, Host::GameMessage), timed (print what
//                    each later command costs up to its finished frame),
//                    props <element id> <json>, scroll <element id>, prewarm (Host::Prewarm),
//                    bounds <CSS selector> (settled visible border boxes in dp),
//                    device-reset (bgfx: device loss and restore, as after a lost EGL context),
//                    same (the screen shows the picture `mark` remembered), pack-bytes <max> (the decoded pack
//                    pictures alive are at most max bytes), covered-same <x> <y> <bx> <by> <mx> <my> <nx> <ny> <side>
//                    (the squares at x,y and bx,by agree within 1 wherever the squares at mx,my and nx,ny, the same
//                    icon over two backgrounds, are equal: where an opaque glyph covers),
//                    submitted <min> <max> (the UI's bgfx render items in the last frame are within),
//                    made <max> (textures the last drawn frame created)
//
// Draws through the UI's bgfx backend on bgfx's GLES 3.0 renderer (Mesa llvmpipe, headless),
// the engine configuration, with the tool acting as the frame owner: N UI views from
// storm::render::kUiViewBegin (default kUiViewCount, the engine's range), and game pictures
// decoded from --game-root's texture files (the engine takes them from its texture module).
//
// A game interface instead of a document: --interface model.json renders a recorded
// interface model through the screen routing (--state dialogue=state.json feeds a state
// channel). Extra script commands: interface <model.json> (a newer revision),
// text <answer> (accepts the pending text editor request). Engine actions are printed as
// "command <engine queue line>".
//
// The HUD: --state channel=file.json, repeated, feeds recorded state channels in the
// order given (gameplay, combat, vitals, worldInfo, contextAction, landCommands). The
// channel "presentation" is the platform host's; without one the capture uses an idle game
// in front ({"screen":"","loading":false,"cinematic":false,"dialogue":false,"live":true})
// and says so. Extra script commands: state <channel> <file.json>, back (the back key),
// cancel (the platform takes the gestures away), wants <x> <y> (prints whether a pointer
// going down there belongs to the UI). HUD input is printed as "command <line>" and, when
// it uses a latest-value slot, "command[<slot>] <line>".
//
// Frame cost: bench <frames> [<channel> <a.json> <b.json>] runs that many frames as a
// host does (every frame drawn, as in the engine frame; an unchanged one composites the UI
// layer the last drawn one left), and prints what they cost (Host::LastFrameStats: CPU of
// update and render, GPU wait, rebuilds, layout, meshes, draw calls, texture uploads).
// With a channel the two states alternate every frame (a HUD that changes each frame);
// the channel "interface" alternates two interface models instead. "redraw" draws every
// frame (Host::Frame, the cost of a frame while something animates); "drag <x> <y> <dx> <dy>"
// holds a pointer down at x,y, moves it by dx,dy every frame and lifts it on the last (a list
// scroll; a following "bench" measures the fling). Where bgfx's GPU timer works it also
// prints the GPU time per drawn frame, every layer and filter pass included.
//
// The touch interface's scripts are attached over the fixture game (tools/script_game.h), as a phone attaches them
// over the game's program: the script screens and the HUD scenes are drawn by their scripts.
//
// Sizes and script coordinates are in dp. The clock is simulated (60 frames a second),
// so captures are repeatable. Reported actions go to stdout as "action id verb value".
#include "../src/numbers.h"
#include "script_game.h"
#include "storm_ui/backend_bgfx.h"
#include "storm_ui/host_tools.h"
#include "storm_ui/interface_model.h"
#include "storm_ui/ui.h"
#include "storm/render/depth_stencil.hpp"
#include "formats.hpp"
#include "texture_file.hpp"
#include "tx_header.hpp"

#include <bgfx/bgfx.h>
#include <RmlUi/Core.h>
#include <cstdarg>

#include <plutovg.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <unordered_map>
#include <span>
#include <cctype>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

namespace
{

// `rgba`: premultiplied RGBA8 rows, bottom row first (GL read-back order).
bool SavePng(const std::vector<unsigned char> &rgba, int width, int height, const std::string &path)
{
    plutovg_surface_t *surface = plutovg_surface_create(width, height);
    unsigned char *data = plutovg_surface_get_data(surface);
    const int stride = plutovg_surface_get_stride(surface);
    for (int y = 0; y < height; ++y)
    {
        const unsigned char *source = &rgba[static_cast<size_t>(height - 1 - y) * width * 4]; // GL rows run bottom-up
        auto *target = reinterpret_cast<uint32_t *>(data + static_cast<size_t>(y) * stride);
        for (int x = 0; x < width; ++x) // premultiplied RGBA → premultiplied ARGB32
            target[x] = static_cast<uint32_t>(source[x * 4 + 3]) << 24 | static_cast<uint32_t>(source[x * 4]) << 16 |
                        static_cast<uint32_t>(source[x * 4 + 1]) << 8 | source[x * 4 + 2];
    }
    const bool ok = plutovg_surface_write_to_png(surface, path.c_str());
    plutovg_surface_destroy(surface);
    return ok;
}

std::string ReadFile(const std::string &path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        std::fprintf(stderr, "cannot read %s\n", path.c_str());
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

// A recorded interface model (StormUiModels, tests/models); false with the reason printed.
bool ReadModel(const std::string &path, storm::ui::InterfaceModel &model)
{
    std::string error;
    if (storm::ui::ParseInterfaceModel(ReadFile(path), model, &error))
        return true;
    std::fprintf(stderr, "%s: %s\n", path.c_str(), error.c_str());
    return false;
}

// Where frames are drawn and read back.
class Capture
{
  public:
    virtual ~Capture() = default;
    virtual storm::ui::RenderBackend *Backend() = 0;
    virtual void Attach(storm::ui::Host &host) = 0;
    virtual void Frame(storm::ui::Host &host) = 0;
    virtual bool Shot(storm::ui::Host &host, const std::string &path) = 0;
    // The picture as the last frame left it: nothing is settled and no frame is drawn first.
    virtual bool Seen(const std::string &path) = 0;
    virtual std::vector<unsigned char> Pixels() = 0;
    virtual int Width() const = 0; // of Pixels(), px
    // Frames until the backend has no texture work left, then the picture.
    virtual std::vector<unsigned char> Settled(storm::ui::Host &host) = 0;
    virtual bool ResetDevice(float)
    {
        return false;
    }
    // bench: one frame as the platform host draws it; true when one was drawn.
    virtual bool BenchFrame(storm::ui::Host &host) = 0;
    // bgfx render items (draws, and the touch that opens each view) the UI submitted in the last frame.
    virtual int Submitted() = 0;
    // bench: waits until the GPU has finished the frame.
    virtual void Finish() = 0;
    // bench: GPU time of the frame drawn between the two calls (every target: layers, filter
    // passes); false when the GPU timer does not work.
    virtual bool BeginGpuQuery() = 0;
    virtual void EndGpuQuery(double &gpu_ms) = 0;
    // bench: CPU of the UI's part of the last frame, the frame owner's call into the UI backend
    // (Host::Prepare, then Host::Frame or the kept layer's composite, and what the host does after them).
    virtual double UiMilliseconds() const = 0;
};

struct QuietCallback final : bgfx::CallbackI
{
    void fatal(const char *file, uint16_t line, bgfx::Fatal::Enum, const char *message) override
    {
        std::fprintf(stderr, "bgfx fatal %s:%u: %s\n", file, line, message);
        std::abort();
    }
    void traceVargs(const char *, uint16_t, const char *, va_list) override
    {
    }
    void profilerBegin(const char *, uint32_t, const char *, uint16_t) override
    {
    }
    void profilerBeginLiteral(const char *, uint32_t, const char *, uint16_t) override
    {
    }
    void profilerEnd() override
    {
    }
    uint32_t cacheReadSize(uint64_t) override
    {
        return 0;
    }
    bool cacheRead(uint64_t, void *, uint32_t) override
    {
        return false;
    }
    void cacheWrite(uint64_t, const void *, uint32_t) override
    {
    }
    void screenShot(const char *, uint32_t, uint32_t, uint32_t, bgfx::TextureFormat::Enum, const void *, uint32_t,
                    bool) override
    {
    }
    void captureBegin(uint32_t, uint32_t, uint32_t, bgfx::TextureFormat::Enum, bool) override
    {
    }
    void captureEnd() override
    {
    }
    void captureFrame(const void *, uint32_t) override
    {
    }
};

// The capture's game pictures: the texture files (.tx, .dds, .txx) under --game-root, decoded on the CPU and handed to
// the backend as bgfx textures, as the engine's texture module does. Only the picture part of
// the frame owner is used by the backend; the rest is not part of a capture.
class PictureOwner final : public storm::render::FrameOwner
{
  public:
    explicit PictureOwner(std::string root) : root_(std::move(root))
    {
    }
    ~PictureOwner()
    {
        Forget();
    }
    // The device is gone: every texture handle with it.
    void Forget()
    {
        pictures_.clear();
    }
    void DestroyAll()
    {
        for (auto &[name, picture] : pictures_)
            if (bgfx::isValid(picture.texture))
                bgfx::destroy(picture.texture);
        pictures_.clear();
    }

    storm::render::GamePicture AcquireGamePicture(std::string_view path) override
    {
        Picture &picture = Load(path);
        if (picture.result.state == storm::render::GamePicture::State::Ready)
            ++picture.references;
        return picture.result;
    }
    storm::render::GamePicture QueryGamePicture(std::string_view path) override
    {
        return Load(path).result;
    }
    void ReleaseGamePicture(std::string_view path) override
    {
        const auto found = pictures_.find(Key(path));
        if (found == pictures_.end() || found->second.references == 0 || --found->second.references > 0)
            return;
        if (bgfx::isValid(found->second.texture))
            bgfx::destroy(found->second.texture);
        pictures_.erase(found);
    }
    uint16_t BgfxTexture(storm::render::TextureId id) const override
    {
        return id ? uint16_t(id - 1) : bgfx::kInvalidHandle;
    }

    void AddClient(storm::render::FrameClient *, int) override
    {
        Unused("AddClient");
    }
    void RemoveClient(storm::render::FrameClient *) override
    {
        Unused("RemoveClient");
    }
    storm::render::SurfaceMetrics Surface() const override
    {
        Unused("Surface");
    }
    GameTarget CurrentGameTarget() const override
    {
        Unused("CurrentGameTarget");
    }
    bool DeviceReady() const override
    {
        Unused("DeviceReady");
    }
    storm::render::TextureId CreateTexture(const storm::render::TextureDesc &, std::span<const std::byte>) override
    {
        Unused("CreateTexture");
    }
    bool UpdateTexture(storm::render::TextureId, uint16_t, uint16_t, uint16_t, uint16_t,
                       std::span<const std::byte>) override
    {
        Unused("UpdateTexture");
    }
    void DestroyTexture(storm::render::TextureId) override
    {
        Unused("DestroyTexture");
    }
    bool IsFormatSupported(storm::render::PixelFormat) const override
    {
        Unused("IsFormatSupported");
    }

  private:
    struct Picture
    {
        storm::render::GamePicture result;
        bgfx::TextureHandle texture = BGFX_INVALID_HANDLE;
        int references = 0;
    };
    [[noreturn]] static void Unused(const char *call)
    {
        std::fprintf(stderr, "storm_ui_shot: the UI backend called FrameOwner::%s, which a capture does not provide\n",
                     call);
        std::abort();
    }
    static std::string Key(std::string_view path)
    {
        std::string key(path);
        for (char &c : key)
            c = c == '\\' ? '/' : char(std::tolower(static_cast<unsigned char>(c)));
        return key;
    }
    // Game data comes from Windows: each path part is matched without regard to case.
    bool Resolve(const std::string &relative, std::filesystem::path &out) const
    {
        std::error_code error;
        std::filesystem::path current = root_;
        std::stringstream parts(relative);
        std::string part;
        while (std::getline(parts, part, '/'))
        {
            if (part.empty())
                continue;
            std::filesystem::path next;
            for (std::filesystem::directory_iterator it(current, error), last; !error && it != last;
                 it.increment(error))
                if (Key(it->path().filename().string()) == Key(part))
                {
                    next = it->path();
                    break;
                }
            if (next.empty())
                return false;
            current = next;
        }
        out = current;
        return true;
    }
    static std::string Slashes(std::string path)
    {
        std::replace(path.begin(), path.end(), '\\', '/');
        return path;
    }
    // The top level as straight RGBA8, read as the renderer's texture core reads the game's files; the problem, if any.
    static std::string DecodeTop(std::vector<uint8_t> bytes, uint32_t &width, uint32_t &height,
                                 std::vector<uint8_t> &rgba)
    {
        const auto container = storm::texture::DetectTextureContainer(bytes);
        if (container == storm::texture::TextureContainer::Tx)
        {
            storm::texture::TxHeader header;
            if (bytes.size() < storm::texture::kTxHeaderBytes)
                return "truncated header";
            std::memcpy(&header, bytes.data(), sizeof header);
            if (const char *problem = storm::texture::tx_header_problem(header))
                return problem;
            if (bytes.size() - storm::texture::kTxHeaderBytes < header.top_bytes)
                return "truncated level";
            width = header.width;
            height = header.height;
            rgba.resize(size_t(width) * height * 4);
            if (!storm::texture::decode_rgba8(header.format, bytes.data() + storm::texture::kTxHeaderBytes, width,
                                              height, rgba.data()))
                return "format without a decoder";
            return {};
        }
        storm::texture::TextureFile file;
        const auto problem = container == storm::texture::TextureContainer::Dds
                                 ? storm::texture::ParseDdsTexture(std::move(bytes), file)
                                 : storm::texture::ParseTxxTexture(std::move(bytes), file);
        if (problem)
            return problem->reason;
        width = file.layout.width;
        height = file.layout.height;
        rgba.resize(size_t(width) * height * 4);
        if (!storm::texture::decode_rgba8(storm::texture::dxt_d3d_format(file.layout.format), file.level(0, 0).data(),
                                          width, height, rgba.data()))
            return "format without a decoder";
        return {};
    }
    Picture &Load(std::string_view path)
    {
        const std::string key = Key(path);
        auto [found, fresh] = pictures_.try_emplace(key);
        Picture &picture = found->second;
        if (!fresh)
            return picture;
        // The file as the engine's renderer finds a picture's texture name: .tx, .dds or .txx.
        std::filesystem::path file;
        std::string name(path);
        std::replace(name.begin(), name.end(), '/', '\\');
        const auto texture = storm::texture::ResolveTextureFile(
            name, [&](const std::string &candidate) { return Resolve(Slashes(candidate), file); });
        if (!texture || !Resolve(Slashes(*texture), file))
        {
            std::fprintf(stderr, "game picture %s: no texture file under %s\n", key.c_str(), root_.c_str());
            return picture; // Failed
        }
        const std::string text = ReadFile(file.string());
        std::vector<uint8_t> bytes(text.begin(), text.end());
        uint32_t width = 0, height = 0;
        std::vector<uint8_t> rgba;
        const std::string problem = DecodeTop(std::move(bytes), width, height, rgba);
        if (!problem.empty())
        {
            std::fprintf(stderr, "game picture %s: %s\n", key.c_str(), problem.c_str());
            return picture;
        }
        picture.texture = bgfx::createTexture2D(uint16_t(width), uint16_t(height), false, 1, bgfx::TextureFormat::RGBA8,
                                                BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP,
                                                bgfx::copy(rgba.data(), uint32_t(rgba.size())));
        picture.result.state = storm::render::GamePicture::State::Ready;
        picture.result.texture = storm::render::TextureId(picture.texture.idx) + 1;
        picture.result.width = uint16_t(width);
        picture.result.height = uint16_t(height);
        return picture;
    }

    std::string root_;
    std::unordered_map<std::string, Picture> pictures_;
};

// The tool plays the engine's frame owner: bgfx GLES 3.0 on a headless EGL context, an
// RGBA8 + depth/stencil frame buffer standing in for the surface, UI views re-pointed every frame.
class BgfxCapture final : public Capture
{
  public:
    ~BgfxCapture() override
    {
        if (!started_)
            return;
        backend_.reset();
        pictures_->DestroyAll();
        bgfx::destroy(readback_);
        bgfx::destroy(target_);
        bgfx::shutdown();
    }
    bool Start(int width, int height, int views, const std::string &game_root)
    {
        pictures_ = std::make_unique<PictureOwner>(game_root);
        width_ = width;
        height_ = height;
        views_ = uint16_t(views);
        first_view_ = storm::render::kUiViewBegin;
        // bgfx opens the default EGL display: pick Mesa (llvmpipe, as the GL capture) over
        // other vendors' drivers, for the same pixels on every machine.
        setenv("EGL_PLATFORM", "surfaceless", 0);
        if (access(kMesaVendor, R_OK) == 0)
            setenv("__EGL_VENDOR_LIBRARY_FILENAMES", kMesaVendor, 0);
        if (!StartDevice())
            return false;
        std::string error;
        storm::ui::BgfxBackendOptions options;
        options.owner = game_root.empty() ? nullptr : pictures_.get(); // without game files: placeholders
        backend_ = storm::ui::BgfxBackend::Create(options, &error);
        if (!backend_)
        {
            std::fprintf(stderr, "%s\n", error.c_str());
            return false;
        }
        backend_->SetTarget(target_.idx);
        backend_->SetViewport(width, height);
        return true;
    }
    bool ResetDevice(float density) override
    {
        backend_->OnDeviceLost();
        pictures_->Forget();
        bgfx::shutdown(); // handles die with the device, as on a lost EGL context
        started_ = false;
        if (!StartDevice())
            return false;
        backend_->SetTarget(target_.idx);
        // As the engine's frame owner does after a restore: the surface is announced again.
        backend_->OnDeviceRestored();
        storm::render::SurfaceMetrics metrics;
        metrics.width_px = uint32_t(width_), metrics.height_px = uint32_t(height_), metrics.density = density;
        metrics.valid = true;
        backend_->OnSurfaceChanged(metrics);
        return true;
    }
    bool StartDevice()
    {
        bgfx::Init init;
        init.type = bgfx::RendererType::OpenGLES;
        init.swapChain.nwh = nullptr; // headless (EGL pbuffer): no back buffer, 0x0
        init.swapChain.width = 0;
        init.swapChain.height = 0;
        init.callback = &callback_;
        // One thread (no bgfx render thread): the frame times measured here include the backend.
        bgfx::renderFrame();
        if (!bgfx::init(init))
        {
            std::fprintf(stderr, "bgfx::init failed\n");
            return false;
        }
        started_ = true;
        bgfx::TextureHandle attachments[2] = {bgfx::createTexture2D(uint16_t(width_), uint16_t(height_), false, 1,
                                                                    bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_RT),
                                              bgfx::createTexture2D(uint16_t(width_), uint16_t(height_), false, 1,
                                                                    storm::render::DepthStencilFormat(),
                                                                    BGFX_TEXTURE_RT_WRITE_ONLY)};
        color_ = attachments[0];
        target_ = bgfx::createFrameBuffer(2, attachments, true);
        readback_ = bgfx::createTexture2D(uint16_t(width_), uint16_t(height_), false, 1, bgfx::TextureFormat::RGBA8,
                                          BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK);
        return true;
    }
    int Width() const override
    {
        return width_;
    }
    storm::ui::RenderBackend *Backend() override
    {
        return backend_.get();
    }
    void Attach(storm::ui::Host &host) override
    {
        backend_->AttachHost(&host);
    }
    void Frame(storm::ui::Host &) override
    {
        for (uint16_t view = first_view_; view < first_view_ + views_; ++view)
        {
            bgfx::setViewFrameBuffer(view, target_);
            bgfx::setViewRect(view, 0, 0, uint16_t(width_), uint16_t(height_));
            bgfx::setViewClear(view, BGFX_CLEAR_NONE);
            bgfx::setViewMode(view, bgfx::ViewMode::Sequential);
        }
        storm::render::FrameContext frame;
        frame.frame_index = ++frame_index_;
        frame.ui_view_begin = first_view_;
        frame.ui_view_count = views_;
        const auto started = std::chrono::steady_clock::now();
        backend_->OnUiRender(frame);
        ui_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        bgfx::frame();
    }
    int Submitted() override
    {
        // bgfx's stats are those of the frame before the last bgfx::frame(): one more, with nothing in it.
        bgfx::frame();
        return int(bgfx::getStats()->numDraw);
    }
    bool Shot(storm::ui::Host &host, const std::string &path) override
    {
        Frame(host);
        return Seen(path);
    }
    bool Seen(const std::string &path) override
    {
        return SavePng(Pixels(), width_, height_, path);
    }
    std::vector<unsigned char> Settled(storm::ui::Host &host) override
    {
        Frame(host);
        return Pixels();
    }
    std::vector<unsigned char> Pixels() override
    {
        std::vector<unsigned char> rgba(static_cast<size_t>(width_) * height_ * 4);
        bgfx::TextureRegion destination, source;
        destination.init(readback_);
        source.init(color_);
        const bgfx::ViewId read_view = bgfx::ViewId(first_view_ + views_); // after every UI view
        bgfx::blit(read_view, destination, source);
        bgfx::touch(read_view);
        bgfx::TextureRegion whole;
        whole.init(readback_);
        const uint32_t ready = bgfx::read(whole, rgba.data());
        while (bgfx::frame() < ready)
        {
        }
        return rgba;
    }
    bool BenchFrame(storm::ui::Host &host) override
    {
        Frame(host); // the engine frame redraws the UI over every game picture
        return true;
    }
    void Finish() override
    {
        // bgfx::frame() renders inline (single-threaded bgfx); the driver may still be busy.
    }
    bool BeginGpuQuery() override
    {
        return bgfx::getStats()->gpuTimerFreq > 0; // 0: the driver has no GPU timer (llvmpipe)
    }
    void EndGpuQuery(double &gpu_ms) override
    {
        // The timer of the latest frame bgfx has the result of (it lags a frame or two).
        const bgfx::Stats *stats = bgfx::getStats();
        gpu_ms = stats->gpuTimerFreq > 0
                     ? double(stats->gpuTimeEnd - stats->gpuTimeBegin) * 1000.0 / double(stats->gpuTimerFreq)
                     : 0.0;
    }
    double UiMilliseconds() const override
    {
        return ui_ms_;
    }

  private:
    static constexpr const char *kMesaVendor = "/usr/share/glvnd/egl_vendor.d/50_mesa.json";
    QuietCallback callback_;
    std::unique_ptr<PictureOwner> pictures_;
    std::unique_ptr<storm::ui::BgfxBackend> backend_;
    bgfx::FrameBufferHandle target_ = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle color_ = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle readback_ = BGFX_INVALID_HANDLE;
    int width_ = 0;
    int height_ = 0;
    uint16_t first_view_ = 0;
    uint16_t views_ = storm::render::kUiViewCount;
    uint64_t frame_index_ = 0;
    double ui_ms_ = 0.0;
    bool started_ = false;
};

// Command line options (see the top of the file).
struct Options
{
    std::string pack, theme, doc, out = "shot.png", game_root, script, interface, language;
    int views = storm::render::kUiViewCount;
    std::vector<std::string> states;
    int width_dp = 915, height_dp = 412;
    float density = 2.0f;
    float safe[4] = {0, 0, 0, 0}; // safe-area insets in dp
    float ui_scale = 1.0f, hud_opacity = 1.0f;
    int left_handed = 0;
};

// 0, or the exit status of a bad command line.
int ParseOptions(int argc, char **argv, Options &options)
{
    for (int i = 1; i + 1 < argc; i += 2)
    {
        const std::string key = argv[i], value = argv[i + 1];
        if (key == "--pack")
            options.pack = value;
        else if (key == "--theme")
            options.theme = value;
        else if (key == "--doc")
            options.doc = value;
        else if (key == "--out")
            options.out = value;
        else if (key == "--game-root")
            options.game_root = value;
        else if (key == "--fixture")
            storm::ui::ScriptGame::UseGame(value);
        else if (key == "--language")
            options.language = value;
        else if (key == "--display" && std::sscanf(value.c_str(), "%f,%f,%d", &options.ui_scale, &options.hud_opacity,
                                                   &options.left_handed) == 3)
            continue;
        else if (key == "--script")
            options.script = value;
        else if (key == "--interface")
            options.interface = value;
        else if (key == "--state")
            options.states.push_back(value);
        else if (key == "--views" && storm::ui::ParseNumber<int>(value))
            options.views = *storm::ui::ParseNumber<int>(value);
        else if (key == "--safe" && std::sscanf(value.c_str(), "%f,%f,%f,%f", &options.safe[0], &options.safe[1],
                                                &options.safe[2], &options.safe[3]) == 4)
            continue;
        else if (key == "--density" && storm::ui::ParseNumber<float>(value))
            options.density = *storm::ui::ParseNumber<float>(value);
        else if (key == "--size" && std::sscanf(value.c_str(), "%dx%d", &options.width_dp, &options.height_dp) == 2)
            continue;
        else
        {
            std::fprintf(stderr, "unknown option or bad value: %s %s\n", key.c_str(), value.c_str());
            return 2;
        }
    }
    if (options.pack.empty() || (options.doc.empty() && options.interface.empty() && options.states.empty()))
    {
        std::fprintf(stderr,
                     "usage: storm_ui_shot --pack DIR (--doc FILE | --interface JSON | --state CHANNEL=JSON …) [--size "
                     "WxH] [--density D] [--out PNG] [--game-root DIR] [--safe L,T,R,B] [--script S] [--views N] "
                     "[--fixture DIR] [--theme NAME]\n");
        return 2;
    }
    return 0;
}

// Runs the --script commands on the host, a frame of the simulated clock at a time.
class Script
{
  public:
    Script(Capture &capture, storm::ui::Host &host, double &clock, float density, std::string &text_token)
        : capture_(capture), host_(host), clock_(clock), density_(density), text_token_(text_token)
    {
    }
    // Draws frames for `seconds` of the simulated clock (at least one).
    void Run(double seconds)
    {
        const int frames = std::max(1, static_cast<int>(seconds * 60.0 + 0.5));
        for (int i = 0; i < frames; ++i)
        {
            clock_ += 1.0 / 60.0;
            capture_.Frame(host_);
        }
    }
    // The script's commands, ';' between them; the exit status (0 when every command did what it checks).
    int Execute(const std::string &script)
    {
        std::stringstream commands(script);
        std::string command;
        while (std::getline(commands, command, ';'))
            Command(command);
        return status_;
    }

  private:
    void Command(const std::string &command)
    {
        std::stringstream words(command);
        std::string verb;
        words >> verb;
        const auto command_started = std::chrono::steady_clock::now();
        struct Timing // `timed`: what each later command cost, its input and the frame after it, GPU finished
        {
            bool on;
            std::string text;
            std::chrono::steady_clock::time_point started;
            Capture *capture; // the GPU work of the frame is finished through the backend
            storm::ui::Host *host;
            ~Timing()
            {
                if (!on || text.empty())
                    return;
                capture->Finish();
                const double ms =
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
                const storm::ui::FrameStats stats = host->LastFrameStats();
                std::printf(
                    "timed %s: %.2f ms to a finished frame (update %.2f: rebuild %.2f, style %.2f, layout %.2f; render "
                    "%.2f; rebuilds %d touching %d elements, laid out %d "
                    "in %d passes, %d meshes, %d textures of %zu KB)\n",
                    text.c_str(), ms, stats.update_ms, stats.rebuild_ms, stats.style_ms, stats.layout_ms,
                    stats.render_ms, stats.rebuilds, stats.touched, stats.laid_out, stats.layout_passes, stats.geometry,
                    stats.textures, stats.texture_bytes / 1024);
            }
        } timing{
            timed_ && verb != "timed",
            command.substr(command.find_first_not_of(' ') == std::string::npos ? 0 : command.find_first_not_of(' ')),
            command_started, &capture_, &host_};
        if (verb == "timed")
            timed_ = true;
        else if (!Screen(verb, words) && !Game(verb, words) && !Tools(verb, words) && !verb.empty())
        {
            std::fprintf(stderr, "unknown script command %s\n", verb.c_str());
            status_ = 2;
        }
    }

    // Touches, time and what the screen shows: true when `verb` is one of these.
    bool Screen(const std::string &verb, std::stringstream &words)
    {
        if (verb == "down" || verb == "move" || verb == "up")
        {
            int pointer = 0;
            float x = 0, y = 0;
            words >> pointer >> x >> y;
            host_.Touch(verb == "down"   ? storm::ui::TouchPhase::Down
                        : verb == "move" ? storm::ui::TouchPhase::Move
                                         : storm::ui::TouchPhase::Up,
                        pointer, x * density_, y * density_);
            Run(1.0 / 60.0);
        }
        else if (verb == "wait")
        {
            double seconds = 0;
            words >> seconds;
            Run(seconds);
        }
        else if (verb == "shot")
        {
            std::string path;
            words >> path;
            if (!capture_.Shot(host_, path))
                status_ = 6;
        }
        else if (verb == "bounds") // inspect the actual touch/layout boxes, independent of glyph size
            Bounds(words);
        else if (verb == "seen") // seen <file.png>: what the last frame showed (shot settles the texture work first)
        {
            std::string path;
            words >> path;
            if (!capture_.Seen(path))
                status_ = 6;
        }
        else if (verb == "mark") // mark: remembers the picture on the screen (for `whole`)
            marked_ = capture_.Pixels();
        else if (verb ==
                 "whole") // whole: the last frame showed the marked picture still, or the new one with nothing missing
        {
            const std::vector<unsigned char> seen = capture_.Pixels();
            const bool kept = seen == marked_;
            const bool whole = !kept && seen == capture_.Settled(host_);
            std::printf("whole: the frame showed %s\n", kept    ? "the picture before"
                                                        : whole ? "the new picture, whole"
                                                                : "a picture that changed afterwards");
            if (!kept && !whole)
                status_ = 7;
        }
        else if (verb == "submitted") // submitted <min> <max>: the UI's bgfx render items in the last frame
        {
            int min = 0, max = 0;
            words >> min >> max;
            const int submitted = capture_.Submitted();
            std::printf("submitted: %d bgfx render items\n", submitted);
            if (submitted < min || submitted > max)
                status_ = 7;
        }
        else if (verb == "made") // made <max>: textures the last drawn frame created (FrameStats::textures)
        {
            int max = 0;
            words >> max;
            const int made = host_.LastFrameStats().textures;
            std::printf("made: %d textures\n", made);
            if (made > max)
                status_ = 7;
        }
        else if (verb == "arrived") // arrived: the picture on the screen is no longer the marked one
        {
            if (capture_.Pixels() == marked_)
            {
                std::printf("arrived: the marked picture is still on the screen\n");
                status_ = 7;
            }
        }
        else if (verb == "same") // same: the picture on the screen is the marked one
        {
            if (capture_.Pixels() != marked_)
            {
                std::printf("same: the picture on the screen is not the marked one\n");
                status_ = 7;
            }
        }
        else if (verb == "covered-same") // covered-same <x> <y> <bx> <by> <mx> <my> <nx> <ny> <side>
            CoveredSame(words);
        else if (verb == "pack-bytes") // pack-bytes <max>: decoded pack pictures alive (storm::ui::PackImageBytes)
        {
            size_t max = 0;
            words >> max;
            std::printf("pack-bytes: %zu bytes of decoded pack pictures\n", storm::ui::PackImageBytes());
            if (storm::ui::PackImageBytes() > max)
                status_ = 7;
        }
        else
            return false;
        return true;
    }

    void CoveredSame(std::stringstream &words)
    {
        float at[9] = {};
        for (float &value : at)
            words >> value;
        const std::vector<unsigned char> pixels = capture_.Pixels();
        const int width = capture_.Width(), height = static_cast<int>(pixels.size() / 4 / size_t(width)),
                  side = static_cast<int>(at[8] * density_);
        const auto pixel = [&](int square, int x, int y) {
            const int px = static_cast<int>(at[square * 2] * density_) + x,
                      py = height - 1 - (static_cast<int>(at[square * 2 + 1] * density_) + y); // GL rows bottom-up
            return &pixels[(static_cast<size_t>(py) * width + px) * 4];
        };
        int compared = 0, worst = 0;
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
            {
                if (!std::equal(pixel(2, x, y), pixel(2, x, y) + 3, pixel(3, x, y)))
                    continue;
                ++compared;
                for (int c = 0; c < 3; ++c)
                    worst = std::max(worst, std::abs(int(pixel(0, x, y)[c]) - int(pixel(1, x, y)[c])));
            }
        std::printf("covered-same: %d covered pixels, worst channel difference %d\n", compared, worst);
        if (compared == 0 || worst > 1)
            status_ = 7;
    }

    // What the game or the platform hands the host: true when `verb` is one of these.
    bool Game(const std::string &verb, std::stringstream &words)
    {
        if (verb == "toast")
        {
            std::string text;
            std::getline(words, text);
            host_.Toast(text.substr(text.find_first_not_of(' ') == std::string::npos ? 0 : text.find_first_not_of(' ')),
                        "info");
            Run(1.0 / 60.0);
        }
        else if (verb == "message") // message <target|-> <text>: a game log line that leads to target ("-" = nowhere)
        {
            std::string target, text;
            words >> target;
            std::getline(words, text);
            host_.GameMessage(
                text.substr(text.find_first_not_of(' ') == std::string::npos ? 0 : text.find_first_not_of(' ')),
                target == "-" ? "" : target);
            Run(1.0 / 60.0);
        }
        else if (verb == "props") // props <element id> <json object>
        {
            std::string id, json;
            words >> id;
            std::getline(words, json);
            if (!storm::ui::tools::SetProps(host_, id, json))
                std::fprintf(stderr, "props: no component '%s' or bad JSON\n", id.c_str());
            Run(1.0 / 60.0);
        }
        else if (verb == "interface") // interface <model.json>: the next model revision
        {
            std::string path;
            words >> path;
            storm::ui::InterfaceModel model;
            const bool read = ReadModel(path, model);
            const auto set_started = std::chrono::steady_clock::now();
            if (read)
                host_.SetInterface(model);
            else
                status_ = 5;
            const auto set_done = std::chrono::steady_clock::now();
            Run(1.0 / 60.0);
            if (timed_)
                std::printf(
                    "  model applied in %.2f ms, frame call %.2f ms\n",
                    std::chrono::duration<double, std::milli>(set_done - set_started).count(),
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - set_done).count());
        }
        else if (verb == "text") // text <answer>: what the player typed into the editor
        {
            std::string text;
            std::getline(words, text);
            host_.SubmitText(text_token_, text.substr(std::min(text.size(), text.find_first_not_of(' '))), true);
            Run(1.0 / 60.0);
        }
        else if (verb == "state") // state <channel> <file.json>: the next state of a channel
        {
            std::string channel, path;
            words >> channel >> path;
            if (!host_.SetState(channel, ReadFile(path)))
                status_ = 5;
            Run(1.0 / 60.0);
        }
        else if (verb == "back")
        {
            std::printf("back %s\n", host_.WantsBack() ? "ui" : "game");
            host_.Back();
            Run(1.0 / 60.0);
        }
        else if (verb == "cancel")
        {
            host_.CancelInput();
            Run(1.0 / 60.0);
        }
        else if (verb == "wants") // wants <x> <y>: would a pointer going down there belong to the UI?
        {
            float x = 0, y = 0;
            words >> x >> y;
            std::printf("wants %.0f %.0f %s\n", x, y, host_.WantsTouch(x * density_, y * density_) ? "ui" : "game");
        }
        else
            return false;
        return true;
    }

    // Measurements and tool-only host calls: true when `verb` is one of these.
    bool Tools(const std::string &verb, std::stringstream &words)
    {
        if (verb == "bench") // bench <frames> [<channel> <a.json> <b.json> | redraw | drag <x> <y> <dx> <dy>]
            Bench(words);
        else if (verb == "prewarm") // prewarm: Host::Prewarm, as behind a loading screen
        {
            const auto started = std::chrono::steady_clock::now();
            host_.Prewarm();
            std::printf("prewarm: %.1f ms\n",
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
            Run(1.0 / 60.0);
        }
        else if (verb == "device-reset")
        {
            if (!capture_.ResetDevice(density_))
            {
                std::fprintf(stderr, "device-reset: not supported by this backend\n");
                status_ = 2;
            }
            Run(1.0 / 60.0);
        }
        else if (verb == "scroll")
        {
            std::string id;
            words >> id;
            storm::ui::tools::ScrollTo(host_, id);
            Run(0.05);
        }
        else
            return false;
        return true;
    }

    void Bounds(std::stringstream &words)
    {
        std::string selector;
        std::getline(words >> std::ws, selector);
        std::printf("bounds selector=%s\n", selector.c_str());
        Run(0.1);
        Rml::Context *context = Rml::GetContext("storm-ui");
        for (int i = 0; context && i < context->GetNumDocuments(); ++i)
        {
            Rml::ElementList elements;
            context->GetDocument(i)->QuerySelectorAll(elements, selector);
            for (Rml::Element *element : elements)
            {
                if (!element->IsVisible(true))
                    continue;
                const auto position = element->GetAbsoluteOffset(Rml::BoxArea::Border);
                const auto size = element->GetBox().GetSize(Rml::BoxArea::Border);
                std::printf("bounds col=%d x=%.2f y=%.2f w=%.2f h=%.2f action=%s tip=%s\n",
                            element->GetAttribute<int>("data-col", -1), position.x / density_, position.y / density_,
                            size.x / density_, size.y / density_,
                            element->GetAttribute<Rml::String>("data-action", "").c_str(),
                            element->GetAttribute<Rml::String>("data-tip", "").c_str());
            }
        }
    }

    void Bench(std::stringstream &words)
    {
        int frames = 0;
        std::string channel, first, second;
        words >> frames >> channel;
        const bool redraw = channel == "redraw", drag = channel == "drag";
        float drag_x = 0, drag_y = 0, drag_dx = 0, drag_dy = 0;
        if (drag)
            words >> drag_x >> drag_y >> drag_dx >> drag_dy;
        else if (!redraw)
            words >> first >> second;
        const bool alternating = !channel.empty() && !redraw && !drag;
        const std::string alternate[2] = {alternating ? ReadFile(first) : std::string(),
                                          alternating ? ReadFile(second) : std::string()};
        storm::ui::InterfaceModel models[2];
        if (channel == "interface" && !(ReadModel(first, models[0]) && ReadModel(second, models[1])))
        {
            status_ = 5;
            return;
        }
        struct Sum
        {
            double total = 0, worst = 0;
            void Add(double value)
            {
                total += value;
                worst = std::max(worst, value);
            }
        } update, render, gpu, frame, gpu_timer, ui;
        int drawn_frames = 0;
        bool measured = false;
        long rebuilds = 0, laid_out = 0, geometry = 0, draws = 0, masks = 0, layers = 0, cached = 0, textures = 0,
             bytes = 0;
        if (drag)
        {
            host_.Touch(storm::ui::TouchPhase::Down, 1, drag_x * density_, drag_y * density_);
            Run(1.0 / 60.0);
        }
        for (int i = 0; i < frames; ++i)
        {
            const auto started = std::chrono::steady_clock::now();
            if (channel == "interface")
                host_.SetInterface(models[i % 2]);
            else if (alternating)
                host_.SetState(channel, alternate[i % 2]);
            else if (drag)
                host_.Touch(i + 1 < frames ? storm::ui::TouchPhase::Move : storm::ui::TouchPhase::Up, 1,
                            (drag_x + drag_dx * (i + 1)) * density_, (drag_y + drag_dy * (i + 1)) * density_);
            clock_ += 1.0 / 60.0;
            storm::ui::FrameStats stats;
            const bool query = capture_.BeginGpuQuery();
            const bool drew = redraw ? (capture_.Frame(host_), true) : capture_.BenchFrame(host_);
            double frame_gpu = 0;
            if (query)
                capture_.EndGpuQuery(frame_gpu);
            if (drew)
            {
                stats = host_.LastFrameStats();
                ++drawn_frames;
                if (query)
                {
                    measured = true;
                    gpu_timer.Add(frame_gpu);
                }
            }
            const auto drawn = std::chrono::steady_clock::now();
            capture_.Finish();
            const auto finished = std::chrono::steady_clock::now();
            update.Add(stats.update_ms);
            render.Add(stats.render_ms);
            ui.Add(capture_.UiMilliseconds());
            gpu.Add(std::chrono::duration<double, std::milli>(finished - drawn).count());
            frame.Add(std::chrono::duration<double, std::milli>(finished - started).count());
            rebuilds += stats.rebuilds;
            laid_out += stats.laid_out;
            geometry += stats.geometry;
            draws += stats.draws;
            masks += stats.masks;
            layers += stats.layers;
            cached += stats.cached_layers;
            textures += stats.textures;
            bytes += static_cast<long>(stats.texture_bytes);
        }
        const double n = std::max(1, frames), drawn_n = std::max(1, drawn_frames);
        std::printf("bench %d frames%s%s, %d drawn: frame %.2f ms (max %.2f) = update %.2f (max %.2f) + render "
                    "%.2f (max %.2f) + gpu %.2f (max %.2f); "
                    "ui cpu %.3f ms (max %.3f); per frame: rebuilds %.1f, laid out %.1f, meshes %.1f, draws %.1f, "
                    "masks %.1f, layers %.1f (cached %.1f), textures %.2f (%.0f bytes)\n",
                    frames,
                    alternating       ? " alternating "
                    : channel.empty() ? ""
                                      : " ",
                    channel.c_str(), drawn_frames, frame.total / n, frame.worst, update.total / n, update.worst,
                    render.total / n, render.worst, gpu.total / n, gpu.worst, ui.total / n, ui.worst, rebuilds / n,
                    laid_out / n, geometry / n, draws / n, masks / n, layers / n, cached / n, textures / n, bytes / n);
        // Per drawn frame, from bgfx's GPU timer.
        if (measured)
            std::printf("bench gpu per drawn frame: %.3f ms (max %.3f)\n", gpu_timer.total / drawn_n, gpu_timer.worst);
    }

    Capture &capture_;
    storm::ui::Host &host_;
    double &clock_;
    const float density_;
    std::string &text_token_;
    int status_ = 0;
    std::vector<unsigned char> marked_; // `mark`
    bool timed_ = false;
};

} // namespace

int main(int argc, char **argv)
{
    Options options;
    if (const int bad = ParseOptions(argc, argv, options))
        return bad;
    const float density = options.density;
    const int width = static_cast<int>(static_cast<float>(options.width_dp) * density),
              height = static_cast<int>(static_cast<float>(options.height_dp) * density);
    std::string text_token;

    setenv("LIBGL_ALWAYS_SOFTWARE", "1", 0); // same pixels on every machine
    auto capture = std::make_unique<BgfxCapture>();
    if (options.views < 2 || options.views > 1024 || !capture->Start(width, height, options.views, options.game_root))
    {
        std::fprintf(stderr, "no bgfx GLES 3.0 device (EGL surfaceless, texture blit)\n");
        return 3;
    }

    double clock = 0.0;
    const auto files = storm::ui::DirectoryFiles(options.pack);
    std::string error;
    storm::ui::Config config;
    config.check_taps = true; // a drawn tap that maps to nothing is an error
    config.files = files.get();
    config.theme = options.theme;
    config.backend = capture->Backend();
    config.show_errors = true;
    config.verify_unchanged = true;
    config.width = width;
    config.height = height;
    config.density = density;
    config.game_root = options.game_root;
    config.clock = [&clock] { return clock; };
    config.on_action = [](const storm::ui::Action &action) {
        if (action.screen.empty())
            std::printf("action %s %s %s\n", action.node.c_str(), action.verb.c_str(), action.value.c_str());
        else if (action.screen == "hud" && !action.node.empty())
            std::printf("command[%s] %s\n", action.node.c_str(), storm::ui::to_string(action).c_str());
        else
            std::printf("command %s\n", storm::ui::to_string(action).c_str());
    };
    config.on_text_request = [&text_token](const storm::ui::TextRequest &request) {
        text_token = request.token;
        std::printf("text-request \"%s\" \"%s\" at %.0f,%.0f %.0fx%.0f\n", request.title.c_str(), request.text.c_str(),
                    request.x, request.y, request.width, request.height);
    };
    auto host = storm::ui::Host::Create(config, &error);
    if (!host)
    {
        std::fprintf(stderr, "UI host: %s\n", error.c_str());
        return 4;
    }
    capture->Attach(*host);
    // The touch interface's scripts, attached as on a phone: the script screens and the HUD scenes they write.
    host->SetScriptScreens(storm::ui::ScriptGame::Get().Screens(), &storm::ui::ScriptGame::Get().Port());
    host->SetSafeArea(options.safe[0], options.safe[1], options.safe[2], options.safe[3]);
    host->SetDisplayOptions(options.ui_scale, options.hud_opacity, options.left_handed != 0);
    if (!options.language.empty())
        host->SetLanguage(options.language);
    storm::ui::InterfaceModel first;
    if (!options.doc.empty() ? !host->LoadDocument(options.doc)
                             : !options.interface.empty() && !ReadModel(options.interface, first))
    {
        std::fprintf(stderr, "cannot load %s\n", (options.doc + options.interface).c_str());
        return 5;
    }
    if (options.doc.empty() && !options.interface.empty())
        host->SetInterface(first);
    bool presented = false;
    for (const std::string &pair : options.states)
    {
        const size_t equals = pair.find('=');
        if (equals == std::string::npos || !host->SetState(pair.substr(0, equals), ReadFile(pair.substr(equals + 1))))
        {
            std::fprintf(stderr, "cannot feed state %s\n", pair.c_str());
            return 5;
        }
        presented = presented || pair.substr(0, equals) == "presentation";
    }
    if (!options.states.empty() && !presented && options.states.front().rfind("dialogue=", 0) != 0)
    {
        std::fprintf(stderr, "no presentation state given: capturing an idle game in front\n");
        host->SetState("presentation",
                       R"({"screen":"","loading":false,"cinematic":false,"dialogue":false,"live":true})");
    }
    Script script(*capture, *host, clock, density, text_token);
    script.Run(0.05);
    if (!options.game_root.empty())
    {
        // Pictures decode on a worker thread: give them real time, then settle.
        for (int i = 0; i < 40; ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
            script.Run(1.0 / 60.0);
        }
    }

    int status = script.Execute(options.script);
    if (!capture->Shot(*host, options.out))
    {
        std::fprintf(stderr, "cannot write %s\n", options.out.c_str());
        status = 6;
    }
    host.reset();
    capture.reset();
    return status;
}
