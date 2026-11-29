// The sea's depth capture (fx/sea_depth.hpp SeaDepth::Capture) through the shim on OpenGL ES and Vulkan: it reports a
// capture only when it was submitted, so a frame whose transient buffer is used up keeps the sea's hard edges instead
// of reading the last frame's depth, and the next frame captures again. The reflection cube's depth
// (CaptureReflectionFace): a captured face holds the distance along its axis, a face never drawn reads as the sky.
#include "device.hpp"
#include "check_backend.hpp"
#include "storm/fx/sea_depth.hpp"

#include <SDL2/SDL.h>

#include <cstdio>

using namespace storm;

namespace
{
constexpr uint32_t kWidth = 320, kHeight = 180;
constexpr bgfx::ViewId kView = 200;

bool expect(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    return ok;
}

// Takes every transient vertex the frame has left.
void use_up_transient_vertices()
{
    bgfx::VertexLayout layout;
    layout.begin().add(bgfx::Attrib::Position, 4, bgfx::AttribType::Float).end();
    while (const uint32_t left = bgfx::getAvailTransientVertexBuffer(UINT32_MAX, layout))
    {
        bgfx::TransientVertexBuffer buffer;
        bgfx::allocTransientVertexBuffer(&buffer, left, layout);
    }
}
// The distance packed in texel (0, 0) of `face` of the reflection cube (metres for `far_plane`), read back.
float reflection_texel(fx::SeaDepth &sea, uint8_t face, float far_plane)
{
    const bgfx::TextureHandle copy = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::RGBA8,
                                                           BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK);
    bgfx::TextureRegion from, to;
    from.init(sea.Reflection(), 0, 0, 1, 1);
    from.z = face;
    to.init(copy);
    bgfx::blit(kView + 2, to, from);
    uint8_t texel[4] = {};
    const uint32_t ready = bgfx::read(to, texel);
    for (int i = 0; i < 8 && bgfx::frame() < ready; ++i)
        ;
    bgfx::destroy(copy);
    return (texel[0] / 255.0f + texel[1] / 65025.0f + texel[2] / 16581375.0f) * far_plane;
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
    SDL_Window *window = SDL_CreateWindow("sea_depth_capture_check", 0, 0, kWidth, kHeight, 0);
    if (!window || !shim::Context::instance().init(window, kWidth, kHeight, false))
    {
        std::fprintf(stderr, "FAIL: no window: %s\n", SDL_GetError());
        return 1;
    }
    bool ok = true;
    {
        D3DPRESENT_PARAMETERS params{};
        params.BackBufferWidth = kWidth;
        params.BackBufferHeight = kHeight;
        auto *device = new shim::Device(window, params);
        const bgfx::TextureHandle depth =
            bgfx::createTexture2D(kWidth, kHeight, false, 1, bgfx::TextureFormat::D24S8, BGFX_TEXTURE_RT);
        fx::SeaDepth sea;
        ok &= expect(sea.Capture(kView, depth, kWidth, kHeight, 0.1f, 4000.0f), "a capture is submitted");
        bgfx::frame();
        use_up_transient_vertices();
        ok &= expect(!sea.Capture(kView, depth, kWidth, kHeight, 0.1f, 4000.0f),
                     "no transient vertices left: no capture is claimed");
        bgfx::frame();
        ok &= expect(sea.Capture(kView, depth, kWidth, kHeight, 0.1f, 4000.0f), "the next frame captures again");
        ok &= expect(!sea.Capture(kView, BGFX_INVALID_HANDLE, kWidth, kHeight, 0.1f, 4000.0f),
                     "no depth to read: no capture");
        bgfx::frame();

        // A face's depth cleared to 0.5 (1 m near, 4000 m far plane: 2 m along the axis) packed into face 4; face 1
        // only cleared.
        const bgfx::FrameBufferHandle cleared = bgfx::createFrameBuffer(1, &depth, false);
        bgfx::setViewFrameBuffer(kView + 1, cleared);
        bgfx::setViewRect(kView + 1, 0, 0, kWidth, kHeight);
        bgfx::setViewClear(kView + 1, BGFX_CLEAR_DEPTH, 0, 0.5f);
        bgfx::touch(kView + 1);
        ok &= expect(sea.PrepareReflection(kWidth), "a new reflection cube");
        ok &= expect(!sea.PrepareReflection(kWidth), "the same cube kept");
        sea.ClearReflectionFace(kView + 2, 1);
        ok &= expect(sea.CaptureReflectionFace(kView + 3, depth, kWidth, 4, 1.0f, 4000.0f), "a face is captured");
        bgfx::frame();
        const float captured = reflection_texel(sea, 4, 4000.0f);
        std::printf("captured face: %.3f m\n", captured);
        ok &= expect(captured > 1.95f && captured < 2.05f, "the captured face holds the distance along its axis");
        ok &= expect(reflection_texel(sea, 1, 4000.0f) > 3999.0f, "a face never drawn reads as the sky");
        bgfx::destroy(cleared);
        sea.Shutdown();
        bgfx::destroy(depth);
        device->Release();
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
    return ok ? 0 : 1;
}
