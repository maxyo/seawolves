// Raster regression for the grass's packed SHORT4 input. Exercises the actual grass shader and both the first
// transient upload and retained vertex buffer. Integer bytes must not be bound to a float shader attribute.
// Then the lit fragment of a game lit by its hours (fs_port_grass.sc): a blade seen from the side under a high sun is
// darker with a lit plate between it and the sun (the plate's sun shadow) than without.
#include "device.hpp"
#include "ports.hpp"
#include "check_backend.hpp"
#include "environment.hpp"
#include "effects/effects.hpp"
#include "storm/render/effects.hpp"
#include "../../src/libs/location/src/grass_pack.hpp"
#include <SDL2/SDL.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>

using namespace storm;
namespace
{
constexpr unsigned size = 64;
void check(HRESULT value)
{
    if (FAILED(value))
    {
        std::fprintf(stderr, "D3D failure %x\n", unsigned(value));
        std::exit(2);
    }
}

D3DMATRIX multiplied(const D3DMATRIX &a, const D3DMATRIX &b)
{
    D3DMATRIX r{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            for (int k = 0; k < 4; ++k)
                r.m[i][j] += a.m[i][k] * b.m[k][j];
    return r;
}

// Row-vector view from `eye` towards `at` (y up).
D3DMATRIX look_at(const glm::vec3 &eye, const glm::vec3 &at)
{
    const glm::vec3 z = glm::normalize(at - eye), x = glm::normalize(glm::cross(glm::vec3(0, 1, 0), z)),
                    y = glm::cross(z, x);
    D3DMATRIX v{};
    for (int i = 0; i < 3; ++i)
    {
        v.m[i][0] = x[i];
        v.m[i][1] = y[i];
        v.m[i][2] = z[i];
    }
    v.m[3][0] = -glm::dot(x, eye);
    v.m[3][1] = -glm::dot(y, eye);
    v.m[3][2] = -glm::dot(z, eye);
    v.m[3][3] = 1;
    return v;
}

struct PlateVertex
{
    float pos[3];
    float nrm[3];
    uint32_t color;
};
} // namespace
int main()
{
    if (SDL_Init(SDL_INIT_VIDEO))
        return 2;
    host_check::UseBackendFromEnvironment();
    auto *window = SDL_CreateWindow("grass_vertex_check", 0, 0, size, size, 0);
    if (!window || !shim::Context::instance().init(window, size, size, false))
        return 2;
    bool ok = true;
    {
        D3DPRESENT_PARAMETERS params{};
        params.BackBufferWidth = params.BackBufferHeight = size;
        params.EnableAutoDepthStencil = TRUE;
        params.AutoDepthStencilFormat = D3DFMT_D24S8;
        auto *d = new shim::Device(window, params);
        shim::Surface *target = nullptr, *readback = nullptr, *back = nullptr;
        check(d->CreateRenderTarget(size, size, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target, nullptr));
        check(d->CreateOffscreenPlainSurface(size, size, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &readback, nullptr));
        check(d->GetRenderTarget(0, &back));
        shim::Surface *depth = nullptr;
        check(d->GetDepthStencilSurface(&depth));
        auto *shader = new shim::VertexShader;
        shader->port = shim::find_port("grass_main", true);
        const D3DVERTEXELEMENT9 elements[] = {
            {0, 0, D3DDECLTYPE_SHORT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()};
        shim::VertexDeclaration *decl = nullptr;
        check(d->CreateVertexDeclaration(elements, &decl));
        shim::VertexBuffer *vb = nullptr;
        shim::IndexBuffer *ib = nullptr;
        check(
            d->CreateVertexBuffer(4 * sizeof(grass_pack::Vertex), D3DUSAGE_DYNAMIC, 0, D3DPOOL_DEFAULT, &vb, nullptr));
        check(d->CreateIndexBuffer(6 * sizeof(uint32_t), D3DUSAGE_DYNAMIC, D3DFMT_INDEX32, D3DPOOL_DEFAULT, &ib,
                                   nullptr));
        const std::array<uint32_t, 6> indices{0, 1, 2, 2, 1, 3};
        void *data = nullptr;
        check(ib->Lock(0, sizeof(indices), &data, D3DLOCK_DISCARD));
        std::memcpy(data, indices.data(), sizeof(indices));
        check(ib->Unlock());
        // Signs of x/z encode all four corners; height uses a negative signed short; angle9 makes data negative.
        std::array<grass_pack::Vertex, 4> vertices;
        const grass_pack::Window area{10, 20, 12, 22};
        for (int c = 0; c < 4; ++c)
            vertices[c] =
                grass_pack::pack(area, 10, 20, 0, 0, 0, 3, grass_pack::pack_data(4 * 17, 15 * 17, 15 * 17, 9 * 17), c);
        std::printf("input SHORT4 bytes:");
        for (unsigned char b : std::bit_cast<std::array<unsigned char, sizeof(vertices)>>(vertices))
            std::printf("%02x", b);
        std::puts("");
        check(vb->Lock(0, sizeof(vertices), &data, D3DLOCK_DISCARD));
        std::memcpy(data, vertices.data(), sizeof(vertices));
        check(vb->Unlock());
        std::array<std::array<float, 4>, 83> c{};
        for (int i = 0; i < 16; ++i)
        {
            c[i] = {std::sin(i * 6.2831853f / 16), std::cos(i * 6.2831853f / 16), 1, 1};
        }
        c[32] = {1, 0, 0, 0};
        c[33] = {0, 1, 0, 0};
        c[34] = {0, 0, 0, 0};
        c[35] = {0, -0.5f, 0.5f, 1};
        c[37] = {1, 1, 1, 1};
        c[38] = {0, 0, 0, 1};
        c[39] = {0.9f, 1, 0.245f, -0.245f};
        c[40] = {15, -0.5f, 1, 0.8f};
        c[41] = {0.3f, 0.4f, 0.7f, 0.6f};
        c[46] = {0, 0, 2, 0};
        c[47] = {-10, -20, 0, 0};
        c[48] = {10, 50, 0, 0};
        c[49] = {1, 10, 20, 0};
        check(d->SetVertexShaderConstantF(0, c[0].data(), 83));
        // Frames 0-2 without a grass cover; 3: a cover that leaves no blade past its start (0 m), all of it within
        // the transition; 4: one that leaves every blade.
        for (int frame = 0; frame < 5; ++frame)
        {
            const std::array<float, 4> cover = frame < 3    ? std::array<float, 4>{0, 0, 1, 0}
                                               : frame == 3 ? std::array<float, 4>{0, 1.0e6f, 0, 1}
                                                            : std::array<float, 4>{0, 1.0e6f, 1, 1};
            check(d->SetVertexShaderConstantF(82, cover.data(), 1));
            // The blade stands at the world's origin: the camera 5 m from it (still within the finest LOD's distance).
            const std::array<float, 4> places{-10, -20, frame < 3 ? 0.0f : 5.0f, 0};
            check(d->SetVertexShaderConstantF(47, places.data(), 1));
            check(d->BeginScene());
            check(d->SetRenderTarget(0, target));
            check(d->SetDepthStencilSurface(nullptr));
            check(d->Clear(0, nullptr, D3DCLEAR_TARGET, 0xff000000, 1, 0));
            D3DMATRIX identity{};
            for (int i = 0; i < 4; ++i)
                identity.m[i][i] = 1;
            d->SetTransform(D3DTS_WORLD, &identity);
            d->SetTransform(D3DTS_VIEW, &identity);
            d->SetTransform(D3DTS_PROJECTION, &identity);
            d->SetRenderState(D3DRS_ZENABLE, FALSE);
            d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
            d->SetRenderState(D3DRS_LIGHTING, FALSE);
            d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
            d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
            d->SetRenderState(D3DRS_TEXTUREFACTOR, 0xff20e040);
            d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
            d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TFACTOR);
            d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
            d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TFACTOR);
            d->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
            d->SetTexture(0, nullptr);
            d->SetVertexShader(shader);
            d->SetVertexDeclaration(decl);
            d->SetStreamSource(0, vb, 0, sizeof(grass_pack::Vertex));
            d->SetIndices(ib);
            check(d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 4, 0, 2));
            check(d->EndScene());
            check(d->GetRenderTargetData(target, readback));
            D3DLOCKED_RECT locked{};
            check(readback->LockRect(&locked, nullptr, D3DLOCK_READONLY));
            unsigned pixels = 0;
            for (unsigned y = 0; y < size; ++y)
                for (unsigned x = 0; x < size; ++x)
                {
                    const auto *p = static_cast<const unsigned char *>(locked.pBits) + y * locked.Pitch + 4 * x;
                    pixels += p[1] > 180 && p[0] < 100 && p[2] < 100;
                }
            check(readback->UnlockRect());
            check(d->SetRenderTarget(0, back));
            check(d->Present());
            // A1m wide/upright blade under this projection covers32x32 pixels. No wind; quality2; all four corners.
            bool pass = frame == 3 ? pixels == 0 : pixels >= 900 && pixels <= 1156;
            std::printf("%s grass packed raster frame%d: %u green pixels (expected %s)\n", pass ? "PASS" : "FAIL",
                        frame, pixels, frame == 3 ? "0: the cover drops the blade" : "900..1156");
            ok &= pass;
        }
        // ---- the lit fragment: the blade (angle 9: its card faces (0.92, 0, -0.38)) seen along its card's normal from
        // 4 m under a sun nearly overhead; a 3 x 3 m lit plate 2.5 m over it (above the view) is a moving caster ----
        {
            shim::Texture2D *green = nullptr;
            check(d->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &green, nullptr));
            D3DLOCKED_RECT rect{};
            check(green->LockRect(0, &rect, nullptr, 0));
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 4; ++x)
                    std::memcpy(static_cast<uint8_t *>(rect.pBits) + y * rect.Pitch + 4 * x, "\x40\xe0\x20\xff", 4);
            green->UnlockRect(0);
            render::ConfigureEffects(2, {{"fx_ao_volume", 0}, {"fx_lamp_shadows", 0}, {"fx_town_light", 0}});
            environment::State hours = SunlitEnvironment(glm::normalize(glm::vec3(0.1f, 1.0f, 0.05f)));
            hours.legacy_materials = false;
            hours.exposure = 1.0f;
            D3DLIGHT9 sun{};
            sun.Type = D3DLIGHT_DIRECTIONAL;
            sun.Diffuse = {1, 1, 1, 1};
            sun.Direction = {-hours.light_dir.x, -hours.light_dir.y, -hours.light_dir.z};
            const glm::vec3 card(0.92f, 0.0f, -0.38f);
            const D3DMATRIX view = look_at(card * 4.0f + glm::vec3(0, 0.5f, 0), glm::vec3(0, 0.5f, 0));
            const float zn = 0.5f, zf = 50.0f, cot = 3.0f;
            D3DMATRIX projection{};
            projection.m[0][0] = projection.m[1][1] = cot;
            projection.m[2][2] = zf / (zf - zn);
            projection.m[2][3] = 1.0f;
            projection.m[3][2] = -zn * zf / (zf - zn);
            const D3DMATRIX clip = multiplied(view, projection);
            std::array<std::array<float, 4>, 87> lit = {};
            std::copy(c.begin(), c.end(), lit.begin());
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                {
                    lit[32 + i][j] = clip.m[i][j];
                    lit[83 + i][j] = view.m[i][j];
                }
            lit[47] = {-10, -20, 0, 0};
            lit[82] = {0, 0, 1, 0};
            const auto picture = [&](bool plate) {
                unsigned shown = 0;
                for (int frame = 0, settled = 0; settled < 6 || frame < 12; ++frame) // the preset and the sun's layer
                {
                    settled = render::CurrentEffects().pending ? 0 : settled + 1;
                    render::SetSceneEnvironment(hours);
                    check(d->BeginScene());
                    check(d->SetRenderTarget(0, back));
                    check(d->SetDepthStencilSurface(depth));
                    check(d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff000000, 1, 0));
                    D3DMATRIX identity{};
                    for (int i = 0; i < 4; ++i)
                        identity.m[i][i] = 1;
                    d->SetTransform(D3DTS_WORLD, &identity);
                    d->SetTransform(D3DTS_VIEW, &view);
                    d->SetTransform(D3DTS_PROJECTION, &projection);
                    d->SetRenderState(D3DRS_ZENABLE, TRUE);
                    d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
                    d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
                    d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
                    d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
                    d->SetRenderState(D3DRS_FOGENABLE, FALSE);
                    d->SetLight(0, &sun);
                    d->LightEnable(0, TRUE);
                    D3DMATERIAL9 material{};
                    material.Diffuse = material.Ambient = {1, 1, 1, 1};
                    d->SetMaterial(&material);
                    d->SetTexture(0, nullptr);
                    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2);
                    d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
                    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG2);
                    d->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
                    if (plate)
                    {
                        d->SetRenderState(D3DRS_LIGHTING, TRUE);
                        d->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE);
                        const PlateVertex quad[6] = {
                            {{-1.5f, 2.5f, -1.5f}, {0, 1, 0}, 0xffffffff}, {{1.5f, 2.5f, -1.5f}, {0, 1, 0}, 0xffffffff},
                            {{-1.5f, 2.5f, 1.5f}, {0, 1, 0}, 0xffffffff},  {{-1.5f, 2.5f, 1.5f}, {0, 1, 0}, 0xffffffff},
                            {{1.5f, 2.5f, -1.5f}, {0, 1, 0}, 0xffffffff},  {{1.5f, 2.5f, 1.5f}, {0, 1, 0}, 0xffffffff}};
                        check(d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, quad, sizeof(PlateVertex)));
                    }
                    d->SetRenderState(D3DRS_LIGHTING, FALSE);
                    d->SetTexture(0, green);
                    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE2X);
                    d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
                    d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_TEXTURE);
                    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
                    d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
                    d->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_TEXTURE);
                    check(d->SetVertexShaderConstantF(0, lit[0].data(), 87));
                    d->SetVertexShader(shader);
                    d->SetVertexDeclaration(decl);
                    d->SetStreamSource(0, vb, 0, sizeof(grass_pack::Vertex));
                    d->SetIndices(ib);
                    check(d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 4, 0, 2));
                    d->SetVertexShader(nullptr);
                    check(d->EndScene());
                    check(d->GetRenderTargetData(back, readback));
                    D3DLOCKED_RECT locked{};
                    check(readback->LockRect(&locked, nullptr, D3DLOCK_READONLY));
                    shown = static_cast<const unsigned char *>(
                        locked.pBits)[(size / 2) * locked.Pitch + 4 * (size / 2) + 1]; // the blade's middle, green
                    check(readback->UnlockRect());
                    check(d->Present());
                }
                return shown;
            };
            const unsigned open = picture(false), shaded = picture(true);
            const unsigned lit_draws = effects::Host::instance().lighting().last_frame().lit;
            const bool pass = open > 40 && shaded < 0.7f * open && lit_draws >= 2;
            std::printf("%s lit grass of an hours-lit game: green %u in the open, %u under the plate's sun shadow "
                        "(expected below 70%%), %u lit draws\n",
                        pass ? "PASS" : "FAIL", open, shaded, lit_draws);
            ok &= pass;
            render::ConfigureEffects(0, {});
            green->Release();
        }
        d->SetVertexShader(nullptr);
        d->SetStreamSource(0, nullptr, 0, 0);
        d->SetIndices(nullptr);
        d->SetVertexDeclaration(nullptr);
        shader->Release();
        decl->Release();
        vb->Release();
        ib->Release();
        target->Release();
        readback->Release();
        back->Release();
        depth->Release();
        d->Release();
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
    return ok ? 0 : 1;
}
