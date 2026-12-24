// A draw that is not a material (an unlit fixed-function quad of a known colour) into the scene picture of a game lit
// by its hours is written as that colour's light times the exposure in the encoding the material programs write
// (fx_scene_out.sh): what the composite expands it to is the light the game's camera takes. Into another target, or
// in a game whose picture holds its display colours, the colour is written as it is. Where a game's camera takes the
// scene, what the display gets is the camera's own output for that light, also past white. Real GPU readback.
#include "device.hpp"
#include "check_backend.hpp"
#include "storm/environment/state.hpp"
#include "storm/fx/color_lut.hpp"
#include "storm/fx/sky_model.hpp"
#include "storm/render/effects.hpp"

#include <SDL2/SDL.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace storm;
using shim::Device;

namespace
{
constexpr uint32_t kSize = 16;
constexpr uint32_t kColor = 0xFF8040C0; // A, R, G, B

void check(HRESULT result, const char *what)
{
    if (FAILED(result))
    {
        std::fprintf(stderr, "FAIL: %s returned 0x%08x\n", what, static_cast<unsigned>(result));
        std::exit(1);
    }
}

int channel(uint32_t argb, int shift)
{
    return static_cast<int>((argb >> shift) & 0xFF);
}

bool same(uint32_t a, uint32_t b, int near)
{
    for (int shift = 0; shift < 24; shift += 8)
        if (std::abs(channel(a, shift) - channel(b, shift)) > near)
            return false;
    return true;
}

// kColor's light times `exposure` as the material programs write it without a game's camera: sqrt(fxCompressHdr(light *
// exposure)), a light past the picture's white scaled down to it with its hue.
uint32_t encoded(float exposure)
{
    const glm::vec3 c(channel(kColor, 16) / 255.0f, channel(kColor, 8) / 255.0f, channel(kColor, 0) / 255.0f);
    glm::vec3 held = fx::CompressHdr(c * c, exposure);
    held /= std::max(1.0f, std::max(held.x, std::max(held.y, held.z)));
    const glm::vec3 e = glm::sqrt(held) * 255.0f + 0.5f;
    return 0xFF000000u | uint32_t(e.x) << 16 | uint32_t(e.y) << 8 | uint32_t(e.z);
}
// A light already times the exposure (the device's fog colour) as the material programs write it.
uint32_t encoded_light(uint32_t argb)
{
    const glm::vec3 c(channel(argb, 16) / 255.0f, channel(argb, 8) / 255.0f, channel(argb, 0) / 255.0f);
    const glm::vec3 e = glm::sqrt(glm::clamp(fx::CompressHdr(c, 1.0f), 0.0f, 1.0f)) * 255.0f + 0.5f;
    return 0xFF000000u | uint32_t(e.x) << 16 | uint32_t(e.y) << 8 | uint32_t(e.z);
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
    SDL_Window *window = SDL_CreateWindow("scene_out_check", 0, 0, kSize, kSize, 0);
    if (!window || !shim::Context::instance().init(window, kSize, kSize, false))
    {
        std::fprintf(stderr, "FAIL: no selected backend window: %s\n", SDL_GetError());
        return 1;
    }
    bool ok = true;
    {
        D3DPRESENT_PARAMETERS params{};
        params.BackBufferWidth = kSize;
        params.BackBufferHeight = kSize;
        auto *device = new Device(window, params);
        Device &d = *device;
        shim::Surface *target = nullptr, *readback = nullptr, *back = nullptr;
        check(d.CreateRenderTarget(kSize, kSize, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target, nullptr),
              "CreateRenderTarget");
        check(d.CreateOffscreenPlainSurface(kSize, kSize, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &readback, nullptr),
              "CreateOffscreenPlainSurface");
        check(d.GetRenderTarget(0, &back), "GetRenderTarget");

        // The quad over `into` (the scene picture or another target) under `environment`; the middle pixel.
        // fog: 0 none, else the device's fog colour (D3DRS_FOGCOLOR) covering the whole quad.
        const auto draw = [&](shim::Surface *into, const environment::State &environment, uint32_t fog = 0) {
            uint32_t shown = 0;
            for (int frame = 0; frame < 3; ++frame) // the first frames may build the programs
            {
                render::SetSceneEnvironment(environment);
                check(d.BeginScene(), "BeginScene");
                check(d.SetRenderTarget(0, into), "SetRenderTarget");
                check(d.SetDepthStencilSurface(nullptr), "SetDepthStencilSurface");
                check(d.Clear(0, nullptr, D3DCLEAR_TARGET, 0x00000000, 1.0f, 0), "Clear");
                D3DMATRIX identity{};
                identity.m[0][0] = identity.m[1][1] = identity.m[2][2] = identity.m[3][3] = 1.0f;
                d.SetTransform(D3DTS_WORLD, &identity);
                d.SetTransform(D3DTS_VIEW, &identity);
                d.SetTransform(D3DTS_PROJECTION, &identity);
                d.SetRenderState(D3DRS_ZENABLE, FALSE);
                d.SetRenderState(D3DRS_LIGHTING, FALSE);
                d.SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
                d.SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
                d.SetRenderState(D3DRS_FOGENABLE, fog != 0);
                d.SetRenderState(D3DRS_FOGTABLEMODE, D3DFOG_LINEAR);
                d.SetRenderState(D3DRS_FOGCOLOR, fog);
                const float fog_start = 0.0f, fog_end = 0.0f; // the whole quad in the fog
                d.SetRenderState(D3DRS_FOGSTART, *reinterpret_cast<const DWORD *>(&fog_start));
                d.SetRenderState(D3DRS_FOGEND, *reinterpret_cast<const DWORD *>(&fog_end));
                d.SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
                d.SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
                d.SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
                d.SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
                d.SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
                struct QuadVertex
                {
                    float x, y, z;
                    uint32_t diffuse;
                };
                const QuadVertex quad[] = {{-1, -1, .5f, kColor}, {-1, 1, .5f, kColor}, {1, 1, .5f, kColor},
                                           {-1, -1, .5f, kColor}, {1, 1, .5f, kColor},  {1, -1, .5f, kColor}};
                d.SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE);
                check(d.DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, quad, sizeof(QuadVertex)), "Draw");
                check(d.EndScene(), "EndScene");
                check(d.GetRenderTargetData(into, readback), "GetRenderTargetData");
                D3DLOCKED_RECT locked;
                check(readback->LockRect(&locked, nullptr, D3DLOCK_READONLY), "LockRect(readback)");
                std::memcpy(&shown, static_cast<uint8_t *>(locked.pBits) + kSize / 2 * locked.Pitch + kSize / 2 * 4, 4);
                readback->UnlockRect();
                check(d.SetRenderTarget(0, back), "SetRenderTarget(back)");
                check(d.Present(), "Present");
            }
            return shown;
        };
        // `light` (times the exposure) in the scene under a game's camera, through the post chain: what the display
        // gets. `glow`, `layers`: that many additive draws of it, by its alpha, over the first.
        const auto shown_by_camera = [&](const environment::State &environment, uint32_t color, uint32_t glow = 0,
                                         int layers = 0) {
            uint32_t shown = 0;
            // The settings switch at a Present: some frames under the new ones.
            for (int settled = 0; settled < 4; settled = render::CurrentEffects().pending ? 0 : settled + 1)
            {
                render::SetSceneEnvironment(environment);
                check(d.BeginScene(), "BeginScene");
                check(d.Clear(0, nullptr, D3DCLEAR_TARGET, 0x00000000, 1.0f, 0), "Clear");
                D3DMATRIX projection{}; // a perspective one: such a draw makes the frame a 3D scene
                projection.m[0][0] = projection.m[1][1] = projection.m[2][2] = projection.m[2][3] = 1.0f;
                projection.m[3][2] = -0.1f;
                d.SetTransform(D3DTS_PROJECTION, &projection);
                d.SetRenderState(D3DRS_FOGENABLE, FALSE);
                const float quad[][4] = {{-1, -1, 1, 0}, {-1, 1, 1, 0}, {1, 1, 1, 0},
                                         {-1, -1, 1, 0}, {1, 1, 1, 0},  {1, -1, 1, 0}};
                d.SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
                d.SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
                for (int layer = 0; layer <= layers; ++layer)
                {
                    d.SetRenderState(D3DRS_ALPHABLENDENABLE, layer > 0);
                    float vertices[6][4];
                    std::memcpy(vertices, quad, sizeof(quad));
                    for (auto &v : vertices)
                        std::memcpy(&v[3], layer > 0 ? &glow : &color, 4);
                    check(d.DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, vertices, sizeof(vertices[0])), "Draw");
                }
                d.scene_complete();
                check(d.EndScene(), "EndScene");
                shim::Surface *picture = nullptr;
                check(d.GetRenderTarget(0, &picture), "GetRenderTarget(picture)");
                check(d.GetRenderTargetData(picture, readback), "GetRenderTargetData");
                picture->Release();
                D3DLOCKED_RECT locked;
                check(readback->LockRect(&locked, nullptr, D3DLOCK_READONLY), "LockRect(readback)");
                std::memcpy(&shown, static_cast<uint8_t *>(locked.pBits) + kSize / 2 * locked.Pitch + kSize / 2 * 4, 4);
                readback->UnlockRect();
                check(d.Present(), "Present");
            }
            return shown;
        };
        const auto expect = [&](const char *what, uint32_t shown, uint32_t expected, int near = 1) {
            const bool pass = same(shown, expected, near);
            std::printf("%s: %s: %06x, expected %06x\n", pass ? "ok" : "FAIL", what, shown & 0xFFFFFF,
                        expected & 0xFFFFFF);
            ok &= pass;
        };

        environment::State hours;
        hours.legacy_materials = false;
        hours.exposure = 1.5f;
        expect("a game lit by its hours, the scene picture", draw(back, hours), encoded(1.5f));
        hours.exposure = 3.36f;
        expect("the same at night's exposure", draw(back, hours), encoded(3.36f));
        expect("a game lit by its hours, another target", draw(target, hours), kColor);
        expect("the scripts' weather, the scene picture", draw(back, environment::State{}), kColor);
        // The device's fog colour is light times the exposure (environment_weather.cpp), the scene picture holds it
        // so; the scripts' weather draws it as it is.
        constexpr uint32_t kFog = 0xFFC06030;
        hours.exposure = 1.5f;
        expect("a fogged pixel of a game lit by its hours", draw(back, hours, kFog), encoded_light(kFog));
        expect("a fogged pixel of the scripts' weather", draw(back, environment::State{}, kFog), kFog);

        // A warm light past the display's white (pale sand in the sun) reaches a game's camera with its hue: clipped by
        // the channel in the 8-bit scene, its red and green came out equal.
        for (const std::string &error :
             render::ConfigureEffects(2, {{"fx_bloom", 0}, {"fx_smaa", 0}, {"fx_dither", 0}, {"fx_grade", 0}}).errors)
            std::printf("configure: %s\n", error.c_str());
        hours.exposure = 4.0f;
        hours.grade = environment::CameraGrade{.by_luminance = true};
        constexpr uint32_t kSand = 0xFFF8D9AB;
        const auto light_of = [&](uint32_t color) {
            const glm::vec3 c(channel(color, 16) / 255.0f, channel(color, 8) / 255.0f, channel(color, 0) / 255.0f);
            return c * c * hours.exposure;
        };
        const auto meant = [&](glm::vec3 light) {
            const glm::vec3 display = fx::AcesCameraTransform(light, fx::AcesCamera{.by_luminance = true});
            uint32_t argb = 0xFF000000u;
            for (int i = 0; i < 3; ++i)
                argb |= uint32_t(255.0f * (1.055f * std::pow(display[i], 1.0f / 2.4f) - 0.055f) + 0.5f) << (16 - 8 * i);
            return argb;
        };
        expect("sunlit sand under a game's camera", shown_by_camera(hours, kSand), meant(light_of(kSand)), 4);

        // Three layers of a warm glow at half strength over a lit wall: each is a screen in the picture, so the wall
        // stays warm; added, red and green both reached white there and the camera got 16 times its white in both.
        constexpr uint32_t kWall = 0xFFB08050, kGlow = 0x80C08040;
        const auto brightest = [](glm::vec3 v) { return std::max(v.x, std::max(v.y, v.z)); };
        const auto held = [&](uint32_t color) {
            const glm::vec3 l = light_of(color);
            return glm::sqrt(l / (1.0f + 0.9375f * brightest(l)));
        };
        glm::vec3 picture = held(kWall);
        for (int i = 0; i < 3; ++i)
            picture += held(kGlow) * (128.0f / 255.0f) * (1.0f - picture);
        picture *= picture;
        expect("a warm glow over a lit wall under a game's camera", shown_by_camera(hours, kWall, kGlow, 3),
               meant(picture / (1.0f - 0.9375f * brightest(picture))), 4);

        target->Release();
        readback->Release();
        back->Release();
        device->Release();
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::printf(ok ? "PASS: scene output\n" : "FAIL: scene output\n");
    return ok ? 0 : 1;
}
