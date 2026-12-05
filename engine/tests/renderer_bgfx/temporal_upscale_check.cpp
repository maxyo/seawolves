// Arm ASR in the post chain (fx_temporal, renderer_bgfx/fx/README.md "Temporal anti-aliasing") through the shim on
// Vulkan (OpenGL ES has none: not run), the scene at 480 lines upscaled to a 1280 x 720 picture: a still slanted edge,
// stair-stepped without it, comes out smoothed (each row's edge on a straight line) once the jittered frames have
// accumulated, and a cut keeps nothing of the picture before it.
#include "check_backend.hpp"
#include "device.hpp"
#include "effects/effects.hpp"
#include "storm/render/effects.hpp"

#include <SDL2/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace storm;
using shim::Device;

namespace
{
constexpr uint32_t kWidth = 1280, kHeight = 720;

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
    float x, y, z;
    uint32_t color;
};

class Frames
{
  public:
    explicit Frames(Device &device) : d_(device)
    {
        check(d_.GetRenderTarget(0, &back_), "GetRenderTarget");
        check(d_.CreateOffscreenPlainSurface(kWidth, kHeight, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &readback_, nullptr),
              "CreateOffscreenPlainSurface");
    }
    ~Frames()
    {
        readback_->Release();
        back_->Release();
    }

    // A dark far quad and a white wedge in front with a slanted edge, still; `scene`: false draws no 3D (a cut).
    // With `read`, the picture's channel `channel` (0 blue, 1 green, 2 red).
    std::vector<uint8_t> render(bool scene, uint32_t wedge, bool read, int channel = 1)
    {
        check(d_.BeginScene(), "BeginScene");
        check(d_.SetRenderTarget(0, back_), "SetRenderTarget");
        check(d_.Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0xFF000000, 1.0f, 0),
              "Clear");
        if (scene)
        {
            D3DMATRIX identity{};
            identity.m[0][0] = identity.m[1][1] = identity.m[2][2] = identity.m[3][3] = 1.0f;
            d_.SetTransform(D3DTS_WORLD, &identity);
            d_.SetTransform(D3DTS_VIEW, &identity);
            render::SetEffectsCameraView(glm::mat4(1.0f), glm::vec3(0.0f));
            D3DMATRIX projection{};
            projection.m[0][0] = static_cast<float>(kHeight) / kWidth;
            projection.m[1][1] = 1.0f;
            projection.m[2][2] = 100.0f / 99.0f;
            projection.m[2][3] = 1.0f;
            projection.m[3][2] = -100.0f / 99.0f;
            d_.SetTransform(D3DTS_PROJECTION, &projection);
            d_.SetRenderState(D3DRS_ZENABLE, TRUE);
            d_.SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
            d_.SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
            d_.SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
            d_.SetRenderState(D3DRS_LIGHTING, FALSE);
            d_.SetTexture(0, nullptr);
            d_.SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2);
            d_.SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
            d_.SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG2);
            d_.SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
            d_.SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE);
            const Vertex far[6] = {{-40, -30, 10, 0xFF101010}, {40, -30, 10, 0xFF101010}, {-40, 30, 10, 0xFF101010},
                                   {-40, 30, 10, 0xFF101010},  {40, -30, 10, 0xFF101010}, {40, 30, 10, 0xFF101010}};
            check(d_.DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, far, sizeof(Vertex)), "draw (far)");
            // An edge a few degrees off the vertical: the steps of an unsmoothed edge are long and sharp.
            const Vertex edge[3] = {{-3.0f, -3.0f, 5, wedge}, {0.2f, -3.0f, 5, wedge}, {-3.0f, 3.0f, 5, wedge}};
            check(d_.DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, edge, sizeof(Vertex)), "draw (wedge)");
        }
        render::EffectsSceneComplete();
        check(d_.EndScene(), "EndScene");
        std::vector<uint8_t> green;
        if (read)
        {
            check(d_.GetRenderTargetData(back_, readback_), "GetRenderTargetData");
            D3DLOCKED_RECT locked;
            check(readback_->LockRect(&locked, nullptr, D3DLOCK_READONLY), "LockRect");
            green.resize(size_t(kWidth) * kHeight);
            for (uint32_t y = 0; y < kHeight; ++y)
                for (uint32_t x = 0; x < kWidth; ++x)
                    green[size_t(y) * kWidth + x] =
                        static_cast<uint8_t *>(locked.pBits)[y * locked.Pitch + x * 4 + channel];
            readback_->UnlockRect();
        }
        check(d_.Present(), "Present");
        return green;
    }

  private:
    Device &d_;
    shim::Surface *back_ = nullptr, *readback_ = nullptr;
};

// How far each row's crossing of the slanted edge strays from a straight line, in pixels (RMS): the crossing is where
// the row falls through the middle grey from the wedge to the background, between two pixels by their values. The
// steps of an unsmoothed edge put it a fraction of a scene pixel off the line, back and forth.
double stray(const std::vector<uint8_t> &green)
{
    std::vector<double> ys, xs;
    for (uint32_t y = kHeight / 4; y < kHeight * 3 / 4; ++y)
    {
        const uint8_t *row = &green[size_t(y) * kWidth];
        uint32_t x = kWidth / 4; // past the wedge's vertical edge
        while (x + 1 < kWidth && !(row[x] >= 128 && row[x + 1] < 128))
            ++x;
        if (x + 1 >= kWidth)
            continue;
        ys.push_back(y);
        xs.push_back(x + (row[x] - 128.0) / double(row[x] - row[x + 1]));
    }
    const double n = double(ys.size());
    double sy = 0, sx = 0, syy = 0, sxy = 0;
    for (size_t i = 0; i < ys.size(); ++i)
        sy += ys[i], sx += xs[i], syy += ys[i] * ys[i], sxy += ys[i] * xs[i];
    const double slope = (n * sxy - sy * sx) / (n * syy - sy * sy), offset = (sx - slope * sy) / n;
    double squares = 0;
    for (size_t i = 0; i < ys.size(); ++i)
        squares += (xs[i] - slope * ys[i] - offset) * (xs[i] - slope * ys[i] - offset);
    return std::sqrt(squares / n);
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
    SDL_Window *window = SDL_CreateWindow("temporal_upscale_check", 0, 0, kWidth, kHeight, 0);
    if (!window || !shim::Context::instance().init(window, kWidth, kHeight, false))
    {
        std::fprintf(stderr, "FAIL: no window: %s\n", SDL_GetError());
        return 1;
    }
    bool ok = true;
    D3DPRESENT_PARAMETERS params{};
    params.BackBufferWidth = kWidth;
    params.BackBufferHeight = kHeight;
    auto *device = new Device(window, params);
    {
        Frames frames(*device);
        const auto configure = [&](bool temporal) {
            render::ConfigureEffects(1, {{"fx_temporal", temporal ? 1 : 0},
                                         {"fx_msaa", 1},
                                         {"fx_smaa", 0},
                                         {"fx_render_height", 480},
                                         {"fx_sharpen", 0},
                                         {"fx_dither", 0},
                                         {"fx_bloom", 0},
                                         {"fx_tonemap", 0}});
            while (render::CurrentEffects().pending)
                frames.render(true, 0xFFFFFFFF, false);
        };
        configure(true);
        if (!effects::Host::instance().support().temporal)
        {
            // bgfx's OpenGL ES backend has no compute shaders: no temporal anti-aliasing there (fx::SupportsTemporal).
            std::printf("NOT_RUN: this backend has no temporal anti-aliasing\n");
            return 77;
        }
        // Without it the upscaled edge is the scene's steps; with it, after a jitter cycle and more.
        configure(false);
        const double plain = stray(frames.render(true, 0xFFFFFFFF, true));
        configure(true);
        for (int i = 0; i < 40; ++i)
            frames.render(true, 0xFFFFFFFF, false);
        const double smoothed = stray(frames.render(true, 0xFFFFFFFF, true));
        ok &= expect(smoothed < 0.5 * plain, "the edge is smoothed: its rows stray " + std::to_string(smoothed) +
                                                 " pixels from a line, " + std::to_string(plain) +
                                                 " without the upscaler");
        // A cut (a frame without the scene), then a green wedge: no red of the white one is left in it.
        frames.render(false, 0, false);
        const std::vector<uint8_t> red = frames.render(true, 0xFF00FF00, true, 2);
        uint32_t stale = 0;
        for (uint32_t y = kHeight / 4; y < kHeight * 3 / 4; ++y)
            for (uint32_t x = 0; x < kWidth / 2; ++x)
                stale += red[size_t(y) * kWidth + x] > 64;
        ok &= expect(stale == 0, "a cut keeps no history: " + std::to_string(stale) + " pixels keep the white");
    }
    delete device;
    shim::Context::instance().shutdown();
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::printf("%s: temporal_upscale_check\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
