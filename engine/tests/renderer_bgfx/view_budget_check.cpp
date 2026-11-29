// A frame that runs out of game views (Device::new_view, sink_view) through the shim in an SDL window, on OpenGL ES and
// on Vulkan: with the budget lowered below what a frame of render target passes needs, the passes beyond it are left
// out (drawn into the 1 x 1 sink), the targets of the passes before them keep exactly what those drew, and the frame's
// end reports the shortfall once (again only when a frame needs more). Before the sink the passes beyond the budget
// drew into the last view's frame buffer: another pass's target. A side view (Device::side_view) starts without a clear
// whatever its view id was given in an earlier frame: bgfx keeps a view's clear from frame to frame, and an inherited
// clear or discard wiped the ship wake's targets (tall spikes over the sea).
#include "device.hpp"

#include "check_backend.hpp"
#include "log_lines.hpp"

#include <SDL2/SDL.h>

#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace storm;
using shim::Device;

namespace
{
constexpr uint32_t kWidth = 64, kHeight = 32;
constexpr uint32_t kSide = 8; // the offscreen targets, drawn without a depth buffer
constexpr int kTargets = 6;   // one pass each, between the back buffer's two
constexpr int kLeftOut = 3;   // passes beyond the lowered budget: the last two targets' and the back buffer's second

void check(HRESULT result, const char *what)
{
    if (FAILED(result))
    {
        std::fprintf(stderr, "FAIL: %s returned 0x%08x\n", what, static_cast<unsigned>(result));
        std::exit(1);
    }
}

bool expect(bool ok, const std::string &what)
{
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
    return ok;
}

struct Vertex
{
    float x, y, z, rhw;
    uint32_t color;
};

void rect(Device &d, float x0, float y0, float x1, float y1, uint32_t color, const char *what)
{
    const Vertex quad[4] = {
        {x0, y0, 0.5f, 1, color}, {x1, y0, 0.5f, 1, color}, {x0, y1, 0.5f, 1, color}, {x1, y1, 0.5f, 1, color}};
    check(d.DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Vertex)), what);
}

// A target's colour in a frame of generation `g` (0 the full frames, 1 the short ones).
uint32_t TargetColor(int target, int g)
{
    return 0xFF000000u | (static_cast<uint32_t>(40 * target + 20) << 16) | (g ? 0x00F000u : 0x003000u);
}

class Frames
{
  public:
    explicit Frames(Device &device) : d_(device)
    {
        check(d_.GetRenderTarget(0, &back_), "GetRenderTarget");
        check(d_.GetDepthStencilSurface(&depth_), "GetDepthStencilSurface");
        check(d_.CreateOffscreenPlainSurface(kWidth, kHeight, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &back_read_, nullptr),
              "CreateOffscreenPlainSurface (back)");
        check(d_.CreateOffscreenPlainSurface(kSide, kSide, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &target_read_, nullptr),
              "CreateOffscreenPlainSurface (target)");
        for (int i = 0; i < kTargets; ++i)
        {
            check(d_.CreateTexture(kSide, kSide, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
                                   &textures_[i], nullptr),
                  "CreateTexture (target)");
            check(textures_[i]->GetSurfaceLevel(0, &targets_[i]), "GetSurfaceLevel");
        }
    }
    ~Frames()
    {
        for (int i = 0; i < kTargets; ++i)
        {
            targets_[i]->Release();
            textures_[i]->Release();
        }
        target_read_->Release();
        depth_->Release();
        back_read_->Release();
        back_->Release();
    }

    // The back buffer: cleared blue, its left half green; then one pass into each target in its colour; then the
    // back buffer's right half red.
    void render(int generation)
    {
        check(d_.BeginScene(), "BeginScene");
        check(d_.SetRenderTarget(0, back_), "SetRenderTarget (back)");
        check(d_.Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF2040C0, 1.0f, 0), "Clear");
        d_.SetRenderState(D3DRS_ZENABLE, FALSE);
        d_.SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        d_.SetRenderState(D3DRS_LIGHTING, FALSE);
        d_.SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        d_.SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2);
        d_.SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        d_.SetTexture(0, nullptr);
        d_.SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
        rect(d_, 0, 0, kWidth / 2.0f, kHeight, 0xFF20C040, "draw (back, left)");
        check(d_.SetDepthStencilSurface(nullptr), "SetDepthStencilSurface (none)");
        for (int i = 0; i < kTargets; ++i)
        {
            check(d_.SetRenderTarget(0, targets_[i]), "SetRenderTarget (target)");
            rect(d_, 0, 0, kSide, kSide, TargetColor(i, generation), "draw (target)");
        }
        check(d_.SetRenderTarget(0, back_), "SetRenderTarget (back again)");
        check(d_.SetDepthStencilSurface(depth_), "SetDepthStencilSurface (back)");
        rect(d_, kWidth / 2.0f, 0, kWidth, kHeight, 0xFFE02020, "draw (back, right)");
        check(d_.EndScene(), "EndScene");
        views_ = d_.views_used;
        check(d_.Present(), "Present");
    }
    uint32_t views() const
    {
        return views_;
    }
    // The pixel at (x, y) of target `i` (-1: the back buffer), as 0xAARRGGBB.
    uint32_t pixel(int i, uint32_t x, uint32_t y)
    {
        shim::Surface *read = i < 0 ? back_read_ : target_read_;
        check(d_.GetRenderTargetData(i < 0 ? back_ : targets_[i], read), "GetRenderTargetData");
        D3DLOCKED_RECT locked;
        check(read->LockRect(&locked, nullptr, D3DLOCK_READONLY), "LockRect");
        uint32_t value;
        std::memcpy(&value, static_cast<uint8_t *>(locked.pBits) + y * locked.Pitch + x * 4, 4);
        read->UnlockRect();
        return value;
    }

  private:
    Device &d_;
    shim::Surface *back_ = nullptr, *depth_ = nullptr, *back_read_ = nullptr, *target_read_ = nullptr;
    std::array<shim::Texture2D *, kTargets> textures_{};
    std::array<shim::Surface *, kTargets> targets_{};
    uint32_t views_ = 0;
};

// One frame of nothing but `between` (between BeginScene and EndScene).
template <typename Between> void EmptyFrame(Device &d, Between between)
{
    check(d.BeginScene(), "BeginScene (empty)");
    between();
    check(d.EndScene(), "EndScene (empty)");
    check(d.Present(), "Present (empty)");
}

// The side view's case: a frame clears a target green in a side view; the next frame gives that view id a red clear (as
// a game view of an earlier frame leaves one) before the side view opens it again on the same target and draws
// nothing. The target must stay green. Returns its pixel as 0xRRGGBB (0x1000000: not read back).
uint32_t SideViewKeepsTarget(Device &d, uint16_t &first, uint16_t &second)
{
    constexpr uint64_t kPoint = BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP;
    const bgfx::TextureHandle target =
        bgfx::createTexture2D(kSide, kSide, false, 1, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_RT | kPoint);
    const bgfx::TextureHandle staging = bgfx::createTexture2D(kSide, kSide, false, 1, bgfx::TextureFormat::RGBA8,
                                                              BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK | kPoint);
    const bgfx::FrameBufferHandle frame_buffer = bgfx::createFrameBuffer(1, &target, false);
    const auto open = [&](uint16_t &view) {
        view = d.side_view("side view check", target.idx);
        bgfx::setViewFrameBuffer(view, frame_buffer);
        bgfx::setViewRect(view, 0, 0, kSide, kSide);
    };
    EmptyFrame(d, [&] {
        open(first);
        bgfx::setViewClear(first, BGFX_CLEAR_COLOR, 0x00FF00FF);
        bgfx::touch(first);
    });
    std::array<uint8_t, kSide * kSide * 4> pixels{};
    uint32_t ready = 0;
    EmptyFrame(d, [&] {
        bgfx::setViewClear(first, BGFX_CLEAR_COLOR, 0xFF0000FF);
        open(second);
        bgfx::touch(second);
        const bgfx::ViewId copy = d.blit_view(target);
        bgfx::TextureRegion from, to;
        from.init(target);
        to.init(staging);
        bgfx::blit(copy, to, from);
        ready = bgfx::read(to, pixels.data());
    });
    for (int i = 0; i < 8 && shim::Context::instance().last_frame() < ready; ++i)
        EmptyFrame(d, [] {});
    const bool read = shim::Context::instance().last_frame() >= ready;
    bgfx::destroy(frame_buffer);
    bgfx::destroy(staging);
    bgfx::destroy(target);
    const size_t at = (kSide / 2 * kSide + kSide / 2) * 4;
    return read ? (uint32_t{pixels[at]} << 16) | (uint32_t{pixels[at + 1]} << 8) | pixels[at + 2] : 0x1000000u;
}

std::string Hex(uint32_t value)
{
    char text[16];
    std::snprintf(text, sizeof(text), "%08X", value);
    return text;
}
} // namespace

int main()
{
    if (SDL_Init(SDL_INIT_VIDEO) != 0)
    {
        std::fprintf(stderr, "FAIL: SDL video: %s (an X display is needed)\n", SDL_GetError());
        return 1;
    }
    host_check::UseBackendFromEnvironment();
    SDL_Window *window = SDL_CreateWindow("view_budget_check", 0, 0, kWidth, kHeight, 0);
    if (!window || !shim::Context::instance().init(window, kWidth, kHeight, false))
    {
        std::fprintf(stderr, "FAIL: no window: %s\n", SDL_GetError());
        return 1;
    }
    std::atomic<int> reports{0};
    std::string report;
    host_check::CollectLog([&](spdlog::level::level_enum level, std::string_view text) {
        if (level == spdlog::level::err && text.find("view budget exhausted: a frame needed") != std::string_view::npos)
        {
            report = std::string(text);
            ++reports;
        }
    });
    bool ok = true;
    D3DPRESENT_PARAMETERS params{};
    params.BackBufferWidth = kWidth;
    params.BackBufferHeight = kHeight;
    auto *device = new Device(window, params);
    {
        Frames frames(*device);
        // The full frames: every target new and cleared in the first, then one view a pass.
        for (int i = 0; i < 12; ++i)
            frames.render(0);
        const uint32_t full = frames.views();
        ok &= expect(reports == 0, "no shortfall within the budget");
        device->view_budget = static_cast<uint16_t>(full - kLeftOut);
        for (int i = 0; i < 6; ++i)
            frames.render(1);
        ok &= expect(reports == 1 && report.find(std::to_string(kLeftOut) + " views more") != std::string::npos,
                     "the shortfall reported once (" + std::to_string(reports.load()) + "): " + report);
        // The passes within the budget drew this frame's colours, those beyond it nothing: their targets keep the
        // full frames' colours, the back buffer's right half its clear.
        for (int i = 0; i < kTargets; ++i)
        {
            const int expected = i < kTargets - (kLeftOut - 1) ? 1 : 0;
            const uint32_t got = frames.pixel(i, kSide / 2, kSide / 2) & 0xFFFFFFu;
            ok &= expect(got == (TargetColor(i, expected) & 0xFFFFFFu),
                         "target " + std::to_string(i) + ": " + Hex(got) + (expected ? " (drawn)" : " (left out)"));
        }
        ok &= expect((frames.pixel(-1, kWidth / 4, kHeight / 2) & 0xFFFFFFu) == 0x20C040u,
                     "the back buffer's first pass drawn");
        ok &= expect((frames.pixel(-1, 3 * kWidth / 4, kHeight / 2) & 0xFFFFFFu) == 0x2040C0u,
                     "the back buffer's pass beyond the budget left out");
        device->view_budget = Device::kViewBudget;
        frames.render(1);
    }
    uint16_t first = UINT16_MAX, second = UINT16_MAX;
    const uint32_t kept = SideViewKeepsTarget(*device, first, second);
    ok &= expect(first == second, "the side view took the same id both frames (" + std::to_string(first) + ", " +
                                      std::to_string(second) + ")");
    ok &= expect(kept == 0x00FF00u, "a side view keeps its target despite the clear its id had: " + Hex(kept));
    host_check::StopCollectingLog();
    device->Release();
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::printf("%s: view_budget_check\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
