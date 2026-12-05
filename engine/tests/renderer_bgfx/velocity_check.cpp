// The temporal anti-aliasing's motion vectors (fx_temporal, renderer_bgfx/fx/README.md "Temporal anti-aliasing")
// through the shim in an SDL window, on Vulkan (OpenGL ES has none: not run), read back from the velocity target:
// - a still scene under a still camera has no motion, whatever the frame's jitter (the jitter is not motion), while
//   the picture itself is shaken by it;
// - a still quad under a camera moved sideways reads the camera's parallax at its depth (the camera's pass over the
//   scene's depth);
// - a quad moved by a known step whose node hands over its previous world (render::MotionHistory, PreviousWorld)
//   reads its own displacement there, and a still quad in front of it the camera's motion; a quad drawn for the first
//   time reads the camera's motion alone.
// The frames are drawn as the game's Renderer draws them: the device is camera-relative (the view has no translation,
// every world matrix is shifted by minus the camera's position, render::SetEffectsCameraView hands that position),
// with the camera away from the origin, while the nodes track their absolute world.
#include "check_backend.hpp"
#include "device.hpp"
#include "effects/effects.hpp"
#include "storm/render/effects.hpp"
#include "storm/render/motion.hpp"

#include <SDL2/SDL.h>

#include <bgfx/bgfx.h>
#include <bx/math.h>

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
constexpr uint32_t kWidth = 320, kHeight = 240;
constexpr bgfx::ViewId kReadView = 250;
constexpr float kZoom = 1.0f, kFar = 10.0f, kNear = 5.0f, kOccluder = 4.0f;
constexpr float kLift = 7.0f; // the camera's and the scene's height in the absolute world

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

// A point at depth z, x across, through the check's projection: its column in pixels of the picture.
double Column(double x, double z)
{
    const double ndc = x * kZoom * kHeight / kWidth / z;
    return (ndc * 0.5 + 0.5) * kWidth;
}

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

    // One frame: the camera `camera_x` to the side; the far quad over everything; with `box`, the near quad at
    // `box_x`, its node's previous world handed over by `history`; with `occluder`, a still quad in front of the box's
    // right part. With `read`, the picture (BGRA). All at the height kLift, the camera too.
    std::vector<uint8_t> render(float camera_x, bool box, float box_x, render::MotionHistory &history, bool read,
                                bool occluder = false)
    {
        check(d_.BeginScene(), "BeginScene");
        check(d_.SetRenderTarget(0, back_), "SetRenderTarget");
        check(d_.Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0xFF2050A0, 1.0f, 0),
              "Clear");
        D3DMATRIX identity{};
        identity.m[0][0] = identity.m[1][1] = identity.m[2][2] = identity.m[3][3] = 1.0f;
        // The still quads stand at (0, kLift, 0): camera-relative, at the camera's height.
        D3DMATRIX still = identity;
        still.m[3][0] = -camera_x;
        d_.SetTransform(D3DTS_WORLD, &still);
        d_.SetTransform(D3DTS_VIEW, &identity);
        render::SetEffectsCameraView(glm::mat4(1.0f), glm::vec3(camera_x, kLift, 0.0f));
        D3DMATRIX projection{};
        projection.m[0][0] = kZoom * static_cast<float>(kHeight) / kWidth;
        projection.m[1][1] = kZoom;
        projection.m[2][2] = 100.0f / 99.0f;
        projection.m[2][3] = 1.0f;
        projection.m[3][2] = -100.0f / 99.0f;
        d_.SetTransform(D3DTS_PROJECTION, &projection);
        d_.SetRenderState(D3DRS_ZENABLE, TRUE);
        d_.SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
        d_.SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        d_.SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        d_.SetRenderState(D3DRS_LIGHTING, FALSE);
        d_.SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
        d_.SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        d_.SetTexture(0, nullptr);
        d_.SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2);
        d_.SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        d_.SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG2);
        d_.SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
        d_.SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE);
        quad(-40, 40, -30, 30, kFar, 0xFFC08040);
        if (box)
        {
            glm::mat4 world(1.0f); // glm's storage is D3D's: the translation in the fourth row
            world[3][0] = box_x;
            world[3][1] = kLift;
            glm::mat4 device = world;
            device[3][0] -= camera_x;
            device[3][1] -= kLift;
            d_.SetTransform(D3DTS_WORLD, reinterpret_cast<const D3DMATRIX *>(&device));
            const render::PreviousWorld moved(history.Track(world));
            // A slanted edge, so the jitter shows in its pixels.
            const Vertex v[3] = {
                {-1.0f, -1.5f, kNear, 0xFF40E060}, {1.0f, -1.0f, kNear, 0xFF40E060}, {-0.5f, 1.5f, kNear, 0xFF40E060}};
            check(d_.DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, v, sizeof(Vertex)), "draw (box)");
            quad(-1.0f, 0.2f, -0.5f, 0.5f, kNear, 0xFF40E060);
            d_.SetTransform(D3DTS_WORLD, &still);
        }
        if (occluder)
            quad(-1.0f, 3.0f, -0.5f, 0.5f, kOccluder, 0xFF8080F0);
        render::EffectsSceneComplete();
        check(d_.EndScene(), "EndScene");
        std::vector<uint8_t> pixels;
        if (read)
        {
            check(d_.GetRenderTargetData(back_, readback_), "GetRenderTargetData");
            D3DLOCKED_RECT locked;
            check(readback_->LockRect(&locked, nullptr, D3DLOCK_READONLY), "LockRect");
            pixels.resize(size_t(kWidth) * kHeight * 4);
            for (uint32_t y = 0; y < kHeight; ++y)
                std::memcpy(&pixels[size_t(y) * kWidth * 4], static_cast<uint8_t *>(locked.pBits) + y * locked.Pitch,
                            kWidth * 4);
            readback_->UnlockRect();
        }
        check(d_.Present(), "Present");
        return pixels;
    }

  private:
    void quad(float x0, float x1, float y0, float y1, float z, uint32_t color)
    {
        const Vertex v[6] = {{x0, y0, z, color}, {x1, y0, z, color}, {x0, y1, z, color},
                             {x0, y1, z, color}, {x1, y0, z, color}, {x1, y1, z, color}};
        check(d_.DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, v, sizeof(Vertex)), "draw (quad)");
    }

    Device &d_;
    shim::Surface *back_ = nullptr, *readback_ = nullptr;
};

// The velocity target's texel (x, y) of the last frame, in rows of the picture from the top.
struct Velocity
{
    std::vector<float> uv; // two per texel
    float u(uint32_t x, uint32_t y) const
    {
        return uv[(size_t(y) * kWidth + x) * 2];
    }
    float v(uint32_t x, uint32_t y) const
    {
        return uv[(size_t(y) * kWidth + x) * 2 + 1];
    }
};

Velocity read_velocity()
{
    const bgfx::TextureHandle source = effects::Host::instance().temporal().velocity();
    const bgfx::TextureHandle copy = bgfx::createTexture2D(kWidth, kHeight, false, 1, bgfx::TextureFormat::RG16F,
                                                           BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK);
    bgfx::TextureRegion from, to;
    from.init(source, 0, 0, kWidth, kHeight);
    to.init(copy, 0, 0, kWidth, kHeight);
    bgfx::blit(kReadView, to, from);
    std::vector<uint16_t> halves(size_t(kWidth) * kHeight * 2);
    const uint32_t ready = bgfx::read(to, halves.data());
    for (int i = 0; i < 8 && bgfx::frame() < ready; ++i)
        ;
    bgfx::destroy(copy);
    Velocity velocity;
    velocity.uv.resize(halves.size());
    for (size_t i = 0; i < halves.size(); ++i)
        velocity.uv[i] = bx::halfToFloat(halves[i]);
    return velocity;
}

// The largest |u| and |v| over the texels.
float largest(const Velocity &velocity)
{
    float m = 0.0f;
    for (const float value : velocity.uv)
        m = std::max(m, std::abs(value));
    return m;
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
    SDL_Window *window = SDL_CreateWindow("velocity_check", 0, 0, kWidth, kHeight, 0);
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
        render::MotionHistory box, fresh;
        render::ConfigureEffects(1, {{"fx_temporal", 1}, {"fx_dither", 0}});
        while (render::CurrentEffects().pending)
            frames.render(0.0f, true, 0.0f, box, false);
        if (!effects::Host::instance().support().temporal)
        {
            // bgfx's OpenGL ES backend has no compute shaders: no temporal anti-aliasing there (fx::SupportsTemporal).
            std::printf("NOT_RUN: this backend has no temporal anti-aliasing\n");
            return 77;
        }
        ok &= expect(effects::Host::instance().settings().temporal, "fx_temporal is active on this device");

        // A still scene: no motion; the jitter of two frames in a row moves the picture's edges.
        frames.render(0.0f, true, 0.0f, box, false);
        const std::vector<uint8_t> first = frames.render(0.0f, true, 0.0f, box, true);
        const float still = largest(read_velocity());
        const std::vector<uint8_t> second = frames.render(0.0f, true, 0.0f, box, true);
        ok &= expect(still < 1e-4f, "a still scene has no motion (largest " + std::to_string(still) + ")");
        ok &= expect(first != second, "the jitter shakes the picture from frame to frame");

        // The camera 0.2 to the side, the box 0.5 the other way: in a few columns of the far quad left of the box and
        // in the box's middle.
        constexpr float kCamera = 0.2f, kBox = -0.5f;
        frames.render(kCamera, true, kBox, box, false, true);
        const Velocity moved = read_velocity();
        const double far_want = (Column(0.0 - 0.0, kFar) - Column(0.0 - kCamera, kFar)) / kWidth;
        const double box_want = (Column(0.0 - 0.0, kNear) - Column(kBox - kCamera, kNear)) / kWidth;
        const uint32_t row = kHeight / 2;
        const uint32_t far_x = 10, box_x = static_cast<uint32_t>(Column(kBox - 0.9 - kCamera, kNear));
        const uint32_t occluder_x = static_cast<uint32_t>(Column(-0.6, kOccluder)); // over the box
        const double occluder_want = (Column(0.0, kOccluder) - Column(-kCamera, kOccluder)) / kWidth;
        ok &= expect(std::abs(moved.u(far_x, row) - far_want) < 1e-3 && std::abs(moved.v(far_x, row)) < 1e-3,
                     "the far quad moves with the camera: " + std::to_string(moved.u(far_x, row)) + " want " +
                         std::to_string(far_want));
        ok &= expect(std::abs(moved.u(box_x, row) - box_want) < 1e-3 && std::abs(moved.v(box_x, row)) < 1e-3,
                     "the box moves by its own step: " + std::to_string(moved.u(box_x, row)) + " want " +
                         std::to_string(box_want));

        ok &= expect(std::abs(moved.u(occluder_x, row) - occluder_want) < 1e-3,
                     "a still quad in front of the box moves with the camera: " +
                         std::to_string(moved.u(occluder_x, row)) + " want " + std::to_string(occluder_want));

        // The same box again from a node never drawn before: the camera's motion alone at its depth.
        frames.render(kCamera, true, kBox, fresh, false);
        frames.render(0.0f, true, kBox, fresh, false);
        frames.render(kCamera, true, kBox, box, false); // `box` was not drawn in the frame before: new as well
        const Velocity fresh_box = read_velocity();
        const double camera_only = (Column(kBox - 0.0, kNear) - Column(kBox - kCamera, kNear)) / kWidth;
        ok &=
            expect(std::abs(fresh_box.u(box_x, row) - camera_only) < 1e-3,
                   "a box without a previous frame moves with the camera: " + std::to_string(fresh_box.u(box_x, row)) +
                       " want " + std::to_string(camera_only));
    }
    delete device;
    shim::Context::instance().shutdown();
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::printf("%s: velocity_check\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
