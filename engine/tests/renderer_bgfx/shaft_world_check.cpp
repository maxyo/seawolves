// The sun shafts see the world only: an interface the game draws into the scene before it asks for the post chain
// (Renderer::MakePostProcess) does not count as something in front of the sky. A frame looks at a low sun over a dark
// ground on «Высокая»; a screen-space quad is drawn over the sky beside the sun before the scene ends. Away from the
// quad the picture must be the one the same frame draws without it: no rays from the quad, no change in the sun's
// covered share. Real GPU readback, on OpenGL ES and Vulkan.
#include "device.hpp"
#include "check_backend.hpp"
#include "effects/effects.hpp"
#include "environment.hpp"
#include "storm/render/effects.hpp"

#include <SDL2/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace storm;
using shim::Device;

namespace
{
constexpr uint32_t kSize = 256;
// The interface quad, in pixels: over the sky, its left edge inside the sun's shaft source (the sun stands at x 128).
constexpr float kQuadLeft = 134, kQuadRight = 170, kQuadTop = 90, kQuadBottom = 116;

void check(HRESULT result, const char *what)
{
    if (FAILED(result))
    {
        std::printf("FAIL: %s\n", what);
        std::exit(1);
    }
}

using Picture = std::vector<uint8_t>; // BGRA rows

class Frames
{
  public:
    explicit Frames(Device &device) : d_(device)
    {
        check(d_.CreateOffscreenPlainSurface(kSize, kSize, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &readback_, nullptr),
              "CreateOffscreenPlainSurface");
        check(d_.GetRenderTarget(0, &back_), "GetRenderTarget");
    }
    ~Frames()
    {
        readback_->Release();
        back_->Release();
    }

    // One frame towards +x, the sun 8.5 degrees up ahead: the sky, a dark ground below the horizon, then (`quad`) the
    // interface quad, then the end of the scene; the game picture read back, then presented.
    Picture render(bool quad)
    {
        environment::State state = SunlitEnvironment(glm::normalize(glm::vec3(1.0f, 0.15f, 0.0f)));
        state.sky = true;
        state.sun_light = glm::vec3(1.0f);
        state.shaft_intensity = 1.2f;
        state.shaft_length = 1.0f;
        state.shaft_falloff = 2.0f;
        state.shaft_radius = 0.06f;
        render::SetSceneEnvironment(state);
        check(d_.BeginScene(), "BeginScene");
        check(d_.SetRenderTarget(0, back_), "SetRenderTarget");
        check(d_.Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF000000, 1.0f, 0), "Clear");
        D3DMATRIX identity{};
        identity.m[0][0] = identity.m[1][1] = identity.m[2][2] = identity.m[3][3] = 1.0f;
        D3DMATRIX view{}; // world x to the view's z, y up, -z to the right
        view.m[0][2] = 1.0f;
        view.m[1][1] = 1.0f;
        view.m[2][0] = -1.0f;
        view.m[3][3] = 1.0f;
        const float zn = 1.0f, zf = 1000.0f;
        D3DMATRIX projection{};
        projection.m[0][0] = projection.m[1][1] = 1.0f;
        projection.m[2][2] = zf / (zf - zn);
        projection.m[2][3] = 1.0f;
        projection.m[3][2] = -zn * zf / (zf - zn);
        d_.SetTransform(D3DTS_WORLD, &identity);
        d_.SetTransform(D3DTS_VIEW, &view);
        d_.SetTransform(D3DTS_PROJECTION, &projection);
        glm::mat4 camera; // the game gives the effects its camera as the view matrix
        std::memcpy(&camera, &view, sizeof(camera));
        render::SetEffectsCameraView(camera, glm::vec3(0.0f));
        render::DrawSky();

        d_.SetRenderState(D3DRS_ZENABLE, TRUE);
        d_.SetRenderState(D3DRS_LIGHTING, FALSE);
        d_.SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        d_.SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        d_.SetRenderState(D3DRS_FOGENABLE, FALSE);
        d_.SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        d_.SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        d_.SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        d_.SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
        d_.SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        d_.SetTexture(0, nullptr);
        struct GroundVertex
        {
            float x, y, z;
            uint32_t diffuse;
        };
        constexpr uint32_t kGround = 0xFF203018;
        const GroundVertex ground[] = {{2, -3, -500, kGround}, {500, -3, -500, kGround}, {500, -3, 500, kGround},
                                       {2, -3, -500, kGround}, {500, -3, 500, kGround},  {2, -3, 500, kGround}};
        d_.SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE);
        check(d_.DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, ground, sizeof(GroundVertex)), "Draw(ground)");

        if (quad)
        {
            struct UiVertex
            {
                float x, y, z, rhw;
                uint32_t diffuse;
            };
            constexpr uint32_t kPanel = 0xFF101010;
            const UiVertex panel[] = {{kQuadLeft, kQuadTop, 0, 1, kPanel},     {kQuadRight, kQuadTop, 0, 1, kPanel},
                                      {kQuadRight, kQuadBottom, 0, 1, kPanel}, {kQuadLeft, kQuadTop, 0, 1, kPanel},
                                      {kQuadRight, kQuadBottom, 0, 1, kPanel}, {kQuadLeft, kQuadBottom, 0, 1, kPanel}};
            d_.SetRenderState(D3DRS_ZENABLE, FALSE);
            d_.SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
            check(d_.DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, panel, sizeof(UiVertex)), "Draw(interface)");
        }
        render::EffectsSceneComplete();
        check(d_.EndScene(), "EndScene");
        check(d_.GetRenderTargetData(back_, readback_), "GetRenderTargetData");
        D3DLOCKED_RECT locked;
        check(readback_->LockRect(&locked, nullptr, D3DLOCK_READONLY), "LockRect(readback)");
        Picture picture(kSize * kSize * 4);
        for (uint32_t y = 0; y < kSize; ++y)
            std::memcpy(&picture[y * kSize * 4], static_cast<uint8_t *>(locked.pBits) + y * locked.Pitch, kSize * 4);
        readback_->UnlockRect();
        check(d_.Present(), "Present");
        return picture;
    }

  private:
    Device &d_;
    shim::Surface *readback_ = nullptr, *back_ = nullptr;
};

// The largest difference of a colour channel between the two pictures away from the quad (4 pixels around it left
// out: the anti-aliasing's reach), and that difference summed over the picture.
struct Difference
{
    int largest = 0;
    long sum = 0;
};
Difference away_from_quad(const Picture &a, const Picture &b)
{
    Difference d;
    for (uint32_t y = 0; y < kSize; ++y)
        for (uint32_t x = 0; x < kSize; ++x)
        {
            if (x + 4 >= kQuadLeft && x <= kQuadRight + 4 && y + 4 >= kQuadTop && y <= kQuadBottom + 4)
                continue;
            for (int c = 0; c < 3; ++c)
            {
                const int step = std::abs(a[(y * kSize + x) * 4 + c] - b[(y * kSize + x) * 4 + c]);
                d.largest = std::max(d.largest, step);
                d.sum += step;
            }
        }
    return d;
}
} // namespace

int main()
{
    if (SDL_Init(SDL_INIT_VIDEO) != 0)
    {
        std::printf("FAIL: SDL video: %s (an X display is needed)\n", SDL_GetError());
        return 1;
    }
    host_check::UseBackendFromEnvironment();
    SDL_Window *window = SDL_CreateWindow("shaft_world_check", 0, 0, kSize, kSize, 0);
    if (!window || !shim::Context::instance().init(window, kSize, kSize, false))
    {
        std::printf("FAIL: no selected backend window: %s\n", SDL_GetError());
        return 1;
    }
    bool ok = true;
    {
        D3DPRESENT_PARAMETERS params{};
        params.BackBufferWidth = kSize;
        params.BackBufferHeight = kSize;
        auto *device = new Device(window, params);
        {
            Frames frames(*device);
            render::ConfigureEffects(2, {});
            while (render::CurrentEffects().pending)
                frames.render(false);
            ok = render::CurrentEffects().preset == 2 && effects::Host::instance().settings().sun_shafts;
            std::printf("%s: «Высокая» draws the sun shafts\n", ok ? "ok" : "FAIL");
            // Two frames each way: the first after a change may still build programs or targets.
            frames.render(false);
            const Picture plain = frames.render(false);
            frames.render(true);
            const Picture with_quad = frames.render(true);
            const Difference d = away_from_quad(plain, with_quad);
            const bool same = d.largest <= 2; // the dither's noise moves from frame to frame
            std::printf("%s: an interface quad over the sky beside the sun changes nothing away from it (largest "
                        "difference %d, summed %ld)\n",
                        same ? "ok" : "FAIL", d.largest, d.sum);
            ok &= same;
        }
        device->Release();
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::printf(ok ? "PASS: the sun shafts see the world only\n" : "FAIL: the sun shafts see the world only\n");
    return ok ? 0 : 1;
}
