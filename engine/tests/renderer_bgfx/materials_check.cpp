// A game's own materials (render::EffectsSurfaceMaterial, shaders/fs_ff_pbr.sc) through the shim on a real GPU: a lit
// 4 x 4 m quad facing an orthographic camera, its synthetic maps uniform, the game one that ships its maps
// (render::EffectsGame), «Высокая» unless a case says otherwise. Compared by the mean of the picture's middle:
//   the material draws, and otherwise than the legacy lit program;
//   its normal map leans the light: a texel leaning towards the sun is brighter than a flat one, one leaning away
//   darker; on «Низкая» (no normal maps) the leaning map draws as the flat one; a game's relief of a sail drawn by the
//   legacy lit program (render::SetEffectsGameRelief) leans its light likewise;
//   a smooth material under a sun behind the camera shows a highlight a rough one has not; a metal's highlight takes
//   its colour; the rma map's roughness, metal and occlusion draw as the same constants, and so do a packed material's;
//   the emission map adds its colour by its strength and the scene's emission factor, without any light;
//   the second texture coordinates' baked light multiplies each channel as light, five times (Caribbean
//   Legend's ao_factor), only when set, on a layered material too;
//   the light is the scene environment's (environment::State), and a higher exposure is brighter;
//   a layered material: the mask, on the second texture coordinates, picks the layers (b over g over r over the
//   base), each layer tiles by its own factor and leans the light by its own normal map («Средняя», «Высокая»;
//   «Низкая» draws the layers flat), and a layer whose file is missing draws the base. The layers are DXT1 files the
//   check writes (nothing of a game); a puddle mesh lies over its ground only where its bed passes the wetness's
//   threshold: nothing of it when dry, its deeper bed under water first; the wind bends a plant's vertices its colour
//   marks and leaves unmarked ones where they are; an instanced draw (render::EffectsInstances) places the quad once
//   per record, every record where it says; cut by its alpha it gets a depth pre-pass copy and the picture stays the
//   same texel for texel; a vertex occlusion darkens the ambient by the second texture coordinates'
//   u; a two-sided material lights a back face as its front; the material's own occlusion shades its direct light
//   down to a tenth; the albedo is decoded with the sRGB curve; the shore's wetness history (effects::ShoreWetness)
//   wets each height the water reaches and dries at the game's times; a tree's look
//   (render::EffectsFoliageLook) darkens the ambient by its subsurface map's alpha to the look's power and scales the
//   albedo by its brightness;
//   a painted ground (render::EffectsPaintedGround) blends its slots by the vertices' weights, the higher slot over the
//   lower, each in its projection; a road covers it but for its edge and its mask's holes; a map that cannot be read
//   leaves the model's own material; the objects blending into it take its colour;
//   running water (EffectsSurfaceMaterial::river) shows what is behind it by its vertices' opacity, takes its strip's
//   own colour and foams under a fall.
#include "device.hpp"
#include "check_backend.hpp"
#include "effects/effects.hpp"
#include "effects/layer_arrays.hpp"
#include "effects/sea_height.hpp"
#include "effects/shore_wetness.hpp"
#include "half_float.hpp"
#include "storm/render/effects.hpp"
#include "storm/render/instances.hpp"
#include "storm/render/painted_vertex.hpp"
#include "storm/render/shadow_casters.hpp"

#include <storm_glm.h>

#include <SDL2/SDL.h>

#include <catch2/catch.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <vector>

using namespace storm;
using shim::Device;

namespace bgfx
{
uint32_t getVkPipelinesPending(); // patches/bgfx-vulkan-pipeline-cache.patch
} // namespace bgfx

namespace
{
constexpr uint32_t kSize = 64;

void check(HRESULT result, const char *what)
{
    INFO(what);
    REQUIRE(SUCCEEDED(result));
}

struct Vertex
{
    float pos[3];
    float nrm[3];
    uint32_t color;
    float uv0[2];
    float uv1[2];
};

constexpr DWORD kPaintedFvf = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX4;

struct Mean
{
    float r = 0.0f, g = 0.0f, b = 0.0f;
    float luma() const
    {
        return 0.2126f * r + 0.7152f * g + 0.0722f * b;
    }
};

class Harness
{
  public:
    Harness()
    {
        render::ConfigureEffectsGame({.generates_texture_maps = false});
        render::ConfigureEffects(2, {});
        REQUIRE(SDL_Init(SDL_INIT_VIDEO) == 0);
        host_check::UseBackendFromEnvironment();
        window_ = SDL_CreateWindow("materials_check", 0, 0, kSize, kSize, 0);
        REQUIRE(window_);
        REQUIRE(shim::Context::instance().init(window_, kSize, kSize, false));
        D3DPRESENT_PARAMETERS params{};
        params.BackBufferWidth = kSize;
        params.BackBufferHeight = kSize;
        params.EnableAutoDepthStencil = TRUE;
        params.AutoDepthStencilFormat = D3DFMT_D24S8;
        device_ = new Device(window_, params);
        check(
            device_->CreateOffscreenPlainSurface(kSize, kSize, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &readback_, nullptr),
            "CreateOffscreenPlainSurface");
        check(device_->GetRenderTarget(0, &back_), "GetRenderTarget");
        albedo = Texture(0xFFB4B4B4);
    }
    ~Harness()
    {
        for (shim::Texture2D *texture : made_)
            texture->Release();
        readback_->Release();
        back_->Release();
        device_->Release();
        shim::Context::instance().shutdown();
        SDL_DestroyWindow(window_);
        SDL_Quit();
        render::ConfigureEffectsGame({});
    }

    // A 4 x 4 texture of one A8R8G8B8 texel value, released with the harness.
    shim::Texture2D *Texture(uint32_t argb, bool map = false)
    {
        return Texture([argb](uint32_t, uint32_t) { return argb; }, map);
    }

    // A 4 x 4 texture of the colour `texel(x, y)` (A8R8G8B8).
    shim::Texture2D *Texture(const std::function<uint32_t(uint32_t, uint32_t)> &texel, bool map = false)
    {
        shim::Texture2D *texture = nullptr;
        check(device_->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr), "CreateTexture");
        D3DLOCKED_RECT rect;
        check(texture->LockRect(0, &rect, nullptr, 0), "LockRect");
        for (uint32_t y = 0; y < 4; ++y)
            for (uint32_t x = 0; x < 4; ++x)
                *reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(rect.pBits) + y * rect.Pitch + x * 4) =
                    texel(x, y);
        texture->UnlockRect(0);
        if (map)
            render::DeclareMaterialMap(texture);
        made_.push_back(texture);
        return texture;
    }

    // A 4 x 4 texture with its 3 levels: the first of `fine`, the other two of `coarse` (A8R8G8B8).
    shim::Texture2D *Mipped(uint32_t fine, uint32_t coarse)
    {
        shim::Texture2D *texture = nullptr;
        check(device_->CreateTexture(4, 4, 3, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr), "CreateTexture");
        for (uint32_t level = 0; level < 3; ++level)
        {
            D3DLOCKED_RECT rect;
            check(texture->LockRect(level, &rect, nullptr, 0), "LockRect");
            for (uint32_t y = 0; y < 4u >> level; ++y)
                for (uint32_t x = 0; x < 4u >> level; ++x)
                    *reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(rect.pBits) + y * rect.Pitch + x * 4) =
                        level ? coarse : fine;
            texture->UnlockRect(level);
        }
        made_.push_back(texture);
        return texture;
    }

    // Until the preset is prepared (its programs linked, its self-test run).
    void Settle(int preset)
    {
        render::ConfigureEffects(preset, {});
        for (int frame = 0;; ++frame)
        {
            Render(nullptr);
            if (!render::CurrentEffects().pending && frame > 30)
                return;
            SDL_Delay(5);
        }
    }

    shim::Texture2D *albedo = nullptr;
    shim::Texture2D *second = nullptr; // stage 1 (the second texture coordinates)
    glm::vec3 to_sun{0.5f, 0.3f, -1.0f};
    float sun = 0.8f; // the D3D light's colour
    uint32_t ambient = 0x404040;
    float exposure = 1.0f, emission = 1.0f, sun_scale = 1.0f; // the scene environment's
    float wetness = 0.0f;
    glm::vec3 sky{0.0f};                 // the environment's sky light (an interior window's colour)
    float daylight = 1.0f;               // the environment's twilight: 1 day
    glm::vec3 normal{0.0f, 0.0f, -1.0f}; // the quad's vertices'
    uint32_t clear = 0xFF000000;
    bool blended = false;        // as GEOM sets a blended surface's states
    uint32_t color = 0xFFFFFFFF; // the vertices'
    const render::EffectsSway *sway = nullptr;
    const render::EffectsInstances *instances = nullptr;
    bool cut = false;            // seen in perspective, with the depth test, cut by the texture's alpha from 0.5 up
    bool read = true;            // the picture is read back (the read-back takes the frame's draws for itself)
    std::vector<uint32_t> shown; // the last picture, B, G, R, A a texel
    float wind = 0.0f;           // the environment's wind speed, blowing along the picture's x
    // The quad's corners as a painted ground's vertices, from the corner's 0..1 over it (none: a plain quad).
    std::function<void(glm::vec2, render::PaintedVertex &)> paint;
    std::optional<std::array<float, 2>> uv1; // the second texture coordinates of every vertex, instead of 0..1
    float uv0_shift = 0.0f; // added to the first texture coordinates' u (the second ones run 0..1 over the quad)
    std::array<uint32_t, 2> columns{kSize / 4, 3 * kSize / 4}; // of the picture the mean takes
    std::array<uint32_t, 2> rows{kSize / 4, 3 * kSize / 4};
    std::function<void(Device &)> during;   // within the frame, after the clear (side views of the effects)
    const char *technique = nullptr;        // the technique the renderer executes (render::SetEffectsTechnique)
    shim::Texture2D *game_relief = nullptr; // a game's relief of the legacy draw (render::SetEffectsGameRelief)

    // A layered material's picture once its arrays are there (asked for by the first draw, made on a worker).
    Mean RenderLayered(const render::EffectsSurfaceMaterial &material)
    {
        Render(&material);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (effects::LayerArraysPending() && std::chrono::steady_clock::now() < deadline)
        {
            SDL_Delay(2);
            Render(&material);
        }
        REQUIRE(effects::LayerArraysPending() == 0);
        return Render(&material);
    }

    // The quad with `material` (null: the legacy lit program); the mean of the middle half of the picture.
    Mean Render(const render::EffectsSurfaceMaterial *material)
    {
        // The scene environment the material draws take their light from: the same sun and ambient as the device's
        // lights, linear.
        environment::State environment;
        environment.light_dir = glm::normalize(to_sun);
        environment.sun_dir = environment.light_dir;
        environment.light_color = glm::vec3(sun * sun * sun_scale);
        environment.light_is_sun = true;
        const float fill = float(ambient & 255) / 255.0f;
        environment.ambient = glm::vec3(fill * fill);
        environment.exposure = exposure;
        environment.emission = emission;
        environment.wetness = wetness;
        environment.sky_light = sky;
        environment.twilight = daylight;
        environment.wind_dir = {1.0f, 0.0f};
        environment.wind_speed = wind;
        render::SetSceneEnvironment(environment);
        check(device_->BeginScene(), "BeginScene");
        check(device_->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, clear, 1.0f, 0), "Clear");
        if (during)
            during(*device_);
        D3DMATRIX identity{};
        identity.m[0][0] = identity.m[1][1] = identity.m[2][2] = identity.m[3][3] = 1.0f;
        D3DMATRIX projection{};
        projection.m[0][0] = projection.m[1][1] = 0.5f;
        projection.m[2][2] = 0.1f;
        projection.m[3][3] = 1.0f;
        if (cut)
        {
            projection.m[0][0] = projection.m[1][1] = 2.5f; // the quad fills the picture still
            projection.m[2][2] = 100.0f / 99.0f;
            projection.m[2][3] = 1.0f;
            projection.m[3][2] = -100.0f / 99.0f;
            projection.m[3][3] = 0.0f;
        }
        device_->SetTransform(D3DTS_WORLD, &identity);
        device_->SetTransform(D3DTS_VIEW, &identity);
        device_->SetTransform(D3DTS_PROJECTION, &projection);
        device_->SetRenderState(D3DRS_ZENABLE, cut);
        device_->SetRenderState(D3DRS_ALPHATESTENABLE, cut);
        device_->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);
        device_->SetRenderState(D3DRS_ALPHAREF, 0x80);
        device_->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        device_->SetRenderState(D3DRS_ALPHABLENDENABLE, blended);
        device_->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        device_->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        device_->SetRenderState(D3DRS_LIGHTING, TRUE);
        device_->SetRenderState(D3DRS_AMBIENT, 0xFF000000u | ambient);
        D3DMATERIAL9 surface{};
        surface.Diffuse = surface.Ambient = {1.0f, 1.0f, 1.0f, 1.0f};
        device_->SetMaterial(&surface);
        D3DLIGHT9 light0{};
        light0.Type = D3DLIGHT_DIRECTIONAL;
        light0.Diffuse = {sun, sun, sun, 1.0f};
        const glm::vec3 direction = -glm::normalize(to_sun);
        light0.Direction = {direction.x, direction.y, direction.z};
        device_->SetLight(0, &light0);
        device_->LightEnable(0, sun > 0.0f);
        // As the geometry sets a model's stages: the colour 2x the light, a second texture as a 2x layer.
        device_->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE2X);
        device_->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        device_->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_TEXTURE);
        device_->SetTexture(0, albedo);
        device_->SetTextureStageState(1, D3DTSS_COLOROP, second ? D3DTOP_MODULATE2X : D3DTOP_DISABLE);
        device_->SetTextureStageState(1, D3DTSS_COLORARG1, D3DTA_CURRENT);
        device_->SetTextureStageState(1, D3DTSS_COLORARG2, D3DTA_TEXTURE);
        device_->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
        device_->SetTexture(1, second);
        device_->SetTextureStageState(2, D3DTSS_COLOROP, D3DTOP_DISABLE);
        std::vector<Vertex> quad;
        const float corners[6][2] = {{0, 0}, {1, 0}, {0, 1}, {0, 1}, {1, 0}, {1, 1}};
        for (const auto &c : corners)
            quad.push_back({{-2.0f + 4.0f * c[0], 2.0f - 4.0f * c[1], 5.0f},
                            {normal.x, normal.y, normal.z},
                            color,
                            {c[0] + uv0_shift, c[1]},
                            {uv1 ? (*uv1)[0] : c[0], uv1 ? (*uv1)[1] : c[1]}});
        device_->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2);
        render::SetEffectsTechnique(technique);
        render::SetEffectsGameRelief(game_relief);
        render::SetEffectsSurfaceMaterial(material);
        render::SetEffectsSway(sway);
        render::SetEffectsInstances(instances);
        if (paint)
        {
            std::vector<render::PaintedVertex> painted;
            for (size_t i = 0; i < quad.size(); ++i)
            {
                render::PaintedVertex &v = painted.emplace_back();
                v.position = std::to_array(quad[i].pos);
                v.normal = std::to_array(quad[i].nrm);
                v.uv0 = std::to_array(quad[i].uv0);
                v.uv1 = std::to_array(quad[i].uv1);
                paint({corners[i][0], corners[i][1]}, v);
            }
            device_->SetFVF(kPaintedFvf);
            check(device_->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, painted.data(), sizeof(painted[0])), "draw");
        }
        else
            check(device_->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, quad.data(), sizeof(Vertex)), "draw");
        render::SetEffectsInstances(nullptr);
        render::SetEffectsSurfaceMaterial(nullptr);
        render::SetEffectsSway(nullptr);
        render::SetEffectsGameRelief(nullptr);
        render::SetEffectsTechnique(nullptr);
        if (cut)
            render::EffectsSceneComplete();
        check(device_->EndScene(), "EndScene");
        if (!read)
        {
            check(device_->Present(), "Present");
            return {};
        }
        check(device_->GetRenderTargetData(back_, readback_), "GetRenderTargetData");
        D3DLOCKED_RECT locked;
        check(readback_->LockRect(&locked, nullptr, D3DLOCK_READONLY), "LockRect(readback)");
        Mean mean;
        uint32_t n = 0;
        for (uint32_t y = rows[0]; y < rows[1]; ++y)
            for (uint32_t x = columns[0]; x < columns[1]; ++x, ++n)
            {
                const uint8_t *p = static_cast<uint8_t *>(locked.pBits) + y * locked.Pitch + x * 4; // B, G, R, A
                mean.r += p[2];
                mean.g += p[1];
                mean.b += p[0];
            }
        shown.resize(size_t{kSize} * kSize);
        for (uint32_t y = 0; y < kSize; ++y)
            std::memcpy(&shown[size_t{y} * kSize], static_cast<uint8_t *>(locked.pBits) + y * locked.Pitch, kSize * 4);
        readback_->UnlockRect();
        check(device_->Present(), "Present");
        mean.r /= n;
        mean.g /= n;
        mean.b /= n;
        return mean;
    }

  private:
    SDL_Window *window_ = nullptr;
    Device *device_ = nullptr;
    shim::Surface *readback_ = nullptr, *back_ = nullptr;
    std::vector<shim::Texture2D *> made_;
};

Harness &harness()
{
    static Harness h;
    return h;
}

// A normal map's texel leaning by `x` (-1..1) along the texture's u, which runs along the picture's x.
uint32_t Leaning(float x)
{
    const auto r = static_cast<uint32_t>(std::lround((0.5f + 0.5f * x) * 255.0f));
    return 0xFF000000u | r << 16 | 128u << 8 | 255u;
}

// An 8 x 8 DXT1 file of solid 4 x 4 blocks (colour of block x, y as A8R8G8B8) in the check's own folder; `alpha`: a
// DXT5 one with the colour's alpha.
std::string LayerFile(const std::string &name, const std::function<uint32_t(uint32_t, uint32_t)> &block,
                      bool alpha = false)
{
    static const std::filesystem::path folder = [] {
        const std::filesystem::path path = std::filesystem::temp_directory_path() / "storm_materials_check_layers";
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
        return path;
    }();
    const std::filesystem::path path = folder / (name + ".dds");
    uint32_t header[32] = {};
    std::memcpy(header, "DDS ", 4);
    header[1] = 124;
    header[2] = 0x1 | 0x2 | 0x4 | 0x1000 | 0x80000;
    header[3] = header[4] = 8;
    header[5] = alpha ? 64 : 32;
    header[7] = 1;
    header[19] = 32;
    header[20] = 0x4;
    std::memcpy(&header[21], alpha ? "DXT5" : "DXT1", 4);
    header[27] = 0x1000;
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char *>(header), sizeof(header));
    for (uint32_t by = 0; by < 2; ++by)
        for (uint32_t bx = 0; bx < 2; ++bx)
        {
            const uint32_t c = block(bx, by);
            const uint16_t rgb565 = uint16_t(((c >> 19) & 31) << 11 | ((c >> 10) & 63) << 5 | ((c >> 3) & 31));
            const uint16_t ends[2] = {rgb565, rgb565};
            const uint32_t indices = 0;
            if (alpha)
            {
                const uint8_t alphas[8] = {uint8_t(c >> 24), uint8_t(c >> 24)};
                out.write(reinterpret_cast<const char *>(alphas), 8);
            }
            out.write(reinterpret_cast<const char *>(ends), 4);
            out.write(reinterpret_cast<const char *>(&indices), 4);
        }
    return path.string();
}

std::string SolidLayer(const std::string &name, uint32_t argb)
{
    return LayerFile(name, [argb](uint32_t, uint32_t) { return argb; });
}
} // namespace

TEST_CASE("a material draws, otherwise than the legacy lit program")
{
    Harness &h = harness();
    h.Settle(2);
    const render::EffectsSurfaceMaterial matte{};
    const Mean legacy = h.Render(nullptr);
    const Mean material = h.Render(&matte);
    INFO("legacy " << legacy.luma() << ", material " << material.luma());
    CHECK(material.luma() > 20.0f);
    CHECK(std::fabs(material.luma() - legacy.luma()) > 2.0f);
}

TEST_CASE("the normal map leans the light, on «Средняя» and «Высокая» only")
{
    Harness &h = harness();
    h.to_sun = {0.8f, 0.0f, -0.6f}; // low on the picture's right
    render::EffectsSurfaceMaterial material;
    shim::Texture2D *flat_map = h.Texture(Leaning(0.0f), true);
    shim::Texture2D *towards = h.Texture(Leaning(0.6f), true), *away = h.Texture(Leaning(-0.6f), true);
    for (const int preset : {2, 1, 0})
    {
        h.Settle(preset);
        material.normal = flat_map;
        const Mean flat = h.Render(&material);
        material.normal = towards;
        const Mean lit = h.Render(&material);
        material.normal = away;
        const Mean shaded = h.Render(&material);
        INFO("preset " << preset << ": flat " << flat.luma() << ", towards " << lit.luma() << ", away "
                       << shaded.luma());
        if (preset > 0)
        {
            CHECK(lit.luma() > flat.luma() + 8.0f);
            CHECK(shaded.luma() < flat.luma() - 8.0f);
        }
        else
        {
            // «Низкая» draws the material too, without its normal map.
            const Mean legacy = h.Render(nullptr);
            INFO("legacy " << legacy.luma());
            CHECK(std::fabs(flat.luma() - legacy.luma()) > 2.0f);
            CHECK(std::fabs(lit.luma() - flat.luma()) < 1.0f);
            CHECK(std::fabs(shaded.luma() - flat.luma()) < 1.0f);
        }
    }
    h.Settle(2);
    h.to_sun = {0.5f, 0.3f, -1.0f};
}

TEST_CASE("a game's relief leans a sail's light in the legacy lit program, on «Средняя» and «Высокая» only")
{
    Harness &h = harness();
    h.to_sun = {0.8f, 0.0f, -0.6f}; // low on the picture's right
    h.technique = "shipsail";
    shim::Texture2D *const albedo = h.albedo;
    h.albedo = h.Texture(0xFF404040); // canvas lit from the front and through it: below white
    shim::Texture2D *towards = h.Texture(Leaning(0.6f), true), *away = h.Texture(Leaning(-0.6f), true);
    for (const int preset : {2, 1, 0})
    {
        h.Settle(preset);
        h.game_relief = nullptr;
        const Mean flat = h.Render(nullptr);
        h.game_relief = towards;
        const Mean lit = h.Render(nullptr);
        h.game_relief = away;
        const Mean shaded = h.Render(nullptr);
        INFO("preset " << preset << ": flat " << flat.luma() << ", towards " << lit.luma() << ", away "
                       << shaded.luma());
        if (preset > 0)
        {
            CHECK(lit.luma() > flat.luma() + 8.0f);
            CHECK(shaded.luma() < flat.luma() - 8.0f);
        }
        else
        {
            CHECK(std::fabs(lit.luma() - flat.luma()) < 1.0f);
            CHECK(std::fabs(shaded.luma() - flat.luma()) < 1.0f);
        }
    }
    h.game_relief = nullptr;
    h.technique = nullptr;
    h.albedo = albedo;
    h.Settle(2);
    h.to_sun = {0.5f, 0.3f, -1.0f};
}

TEST_CASE("roughness and metal shape the highlight; the rma map is read as its constants")
{
    Harness &h = harness();
    h.Settle(2);
    h.to_sun = {0.0f, 0.0f, -1.0f}; // behind the camera: the mirror direction
    render::EffectsSurfaceMaterial smooth{.roughness = 0.25f};
    const render::EffectsSurfaceMaterial rough{.roughness = 1.0f};
    const Mean glossy = h.Render(&smooth), matte = h.Render(&rough);
    INFO("smooth " << glossy.luma() << ", rough " << matte.luma());
    CHECK(glossy.luma() > matte.luma() + 15.0f);
    // At roughness 1 the highlight is gone, as the materials were authored: a fully rough metal shows nothing.
    const render::EffectsSurfaceMaterial rough_metal{.roughness = 1.0f, .metallic = 1.0f};
    const Mean dull = h.Render(&rough_metal);
    INFO("rough metal " << dull.luma());
    CHECK(dull.luma() < 3.0f);

    // R 0.25 roughness, G 0 metal, B 1 occlusion.
    render::EffectsSurfaceMaterial mapped{.rma = h.Texture(0xFF4000FFu, true), .roughness = 0.9f, .metallic = 1.0f};
    const Mean from_map = h.Render(&mapped);
    INFO("from the rma map " << from_map.luma());
    CHECK(std::fabs(from_map.r - glossy.r) < 2.0f);
    CHECK(std::fabs(from_map.b - glossy.b) < 2.0f);

    shim::Texture2D *grey = h.albedo;
    h.albedo = h.Texture(0xFFD02020); // red
    const Mean dielectric = h.Render(&smooth);
    smooth.metallic = 1.0f;
    const Mean metal = h.Render(&smooth);
    INFO("red dielectric " << dielectric.r << "/" << dielectric.b << ", red metal " << metal.r << "/" << metal.b);
    CHECK(metal.r > 3.0f * metal.b);       // the highlight in the metal's colour
    CHECK(dielectric.b > metal.b + 10.0f); // a white highlight on the dielectric
    h.albedo = grey;
    h.to_sun = {0.5f, 0.3f, -1.0f};
}

TEST_CASE("a packed material reads its roughness, metal and occlusion where they are packed, and is opaque")
{
    Harness &h = harness();
    h.Settle(2);
    h.to_sun = {0.0f, 0.0f, -1.0f};
    shim::Texture2D *const grey = h.albedo;
    // Roughness 0.25, metal 0, occlusion 0.5: apart, and packed (B, A of the normal map, the albedo's alpha).
    const render::EffectsSurfaceMaterial apart{.normal = h.Texture(0xFF8080FFu, true),
                                               .rma = h.Texture(0xFF400080u, true)};
    const Mean expected = h.Render(&apart);
    const render::EffectsSurfaceMaterial packed{.normal = h.Texture(0x00808040u, true), .packed_normal = true};
    h.albedo = h.Texture(0x80B4B4B4u);
    render::DeclareOcclusionAlpha(h.albedo);
    h.blended = true; // over the black behind: an alpha of the occlusion would halve it
    const Mean drawn = h.Render(&packed);
    const render::EffectsSurfaceMaterial metal{.normal = h.Texture(0xFF808040u, true), .packed_normal = true};
    const Mean as_metal = h.Render(&metal);
    h.blended = false;
    h.albedo = grey;
    h.to_sun = {0.5f, 0.3f, -1.0f};
    INFO("apart " << expected.luma() << ", packed " << drawn.luma() << ", packed metal " << as_metal.luma());
    CHECK(std::fabs(drawn.luma() - expected.luma()) < 2.0f);
    CHECK(std::fabs(as_metal.luma() - expected.luma()) > 5.0f);
}

TEST_CASE("the emission map adds its colour by its strength and the scene's factor")
{
    Harness &h = harness();
    h.Settle(2);
    const float sun = h.sun;
    const uint32_t ambient = h.ambient;
    h.sun = 0.0f;
    h.ambient = 0;
    render::EffectsSurfaceMaterial glowing{.emission = h.Texture(0xFFC00000), .emission_strength = 1.0f};
    const Mean on = h.Render(&glowing);
    h.emission = 0.0f;
    const Mean day = h.Render(&glowing);
    h.emission = 1.0f;
    glowing.emission_strength = 0.0f;
    const Mean off = h.Render(&glowing);
    INFO("glowing " << on.r << "/" << on.g << ", by day " << day.r << ", strength 0 " << off.r);
    CHECK(on.r > 60.0f);
    CHECK(on.g < 5.0f);
    CHECK(day.r < 5.0f);
    CHECK(off.r < 5.0f);
    h.sun = sun;
    h.ambient = ambient;
}

TEST_CASE("the material's own occlusion shades its direct light down to a tenth")
{
    Harness &h = harness();
    h.Settle(2);
    const uint32_t ambient = h.ambient;
    h.ambient = 0;                                                                // the sun alone
    render::EffectsSurfaceMaterial open{.rma = h.Texture(0xFFFF00FFu, true)};     // rough, no metal, no occlusion
    render::EffectsSurfaceMaterial occluded{.rma = h.Texture(0xFFFF0000u, true)}; // occlusion 0
    const float lit = h.Render(&open).luma();
    const float shaded = h.Render(&occluded).luma();
    h.ambient = ambient;
    INFO("occlusion 1 " << lit << ", occlusion 0 " << shaded); // a tenth of the light: sqrt 0.32 of the picture
    CHECK(shaded < 0.45f * lit);
    CHECK(shaded > 0.2f * lit);
}

TEST_CASE("the albedo is decoded with the sRGB curve")
{
    Harness &h = harness();
    h.Settle(2);
    const float sun = h.sun;
    h.sun = 0.0f; // the ambient alone, low: the picture stays proportional to the light's square root
    const render::EffectsSurfaceMaterial plain{};
    shim::Texture2D *const albedo = h.albedo;
    h.albedo = h.Texture(0xFFFFFFFF);
    const float white = h.Render(&plain).luma();
    h.albedo = h.Texture(0xFF808080); // sRGB 0.5 is linear 0.216: sqrt 0.46 of white's (undecoded: 0.71)
    const float grey = h.Render(&plain).luma();
    h.albedo = albedo;
    h.sun = sun;
    INFO("white " << white << ", grey " << grey);
    CHECK(grey < 0.58f * white);
    CHECK(grey > 0.36f * white);
}

TEST_CASE("a tree's look: its subsurface map's alpha to the look's power darkens the ambient, brightness the albedo")
{
    Harness &h = harness();
    h.Settle(2);
    const float sun = h.sun;
    h.sun = 0.0f; // the ambient alone
    render::EffectsFoliageLook look{.ao_strength = 0.0f};
    render::EffectsSurfaceMaterial tree{.foliage = &look, .subsurface = h.Texture(0x80000000)}; // alpha 0.5
    const float open = h.Render(&tree).luma();
    look.ao_strength = 6.0f; // 0.5^6 of the ambient
    const float occluded = h.Render(&tree).luma();
    look.ao_strength = 0.0f;
    look.brightness = 0.25f;
    const float dim = h.Render(&tree).luma();
    h.sun = sun;
    INFO("power 0 " << open << ", power 6 " << occluded << ", brightness 0.25 " << dim);
    CHECK(occluded < 0.3f * open);
    CHECK(dim < 0.65f * open);
    CHECK(dim > 0.35f * open);
}

TEST_CASE("a tree of the later look: the shade's own occlusion, one crown colour, normals towards the viewer")
{
    Harness &h = harness();
    h.Settle(2);
    const float sun = h.sun;
    h.sun = 0.0f; // the ambient alone; nothing hides the sun
    render::EffectsFoliageLook look{.ao_strength = 0.0f, .shade_ao_strength = 0.0f};
    render::EffectsSurfaceMaterial leaves{.foliage = &look, .subsurface = h.Texture(0x40808080)}; // alpha 0.25
    const auto open = h.Render(&leaves);
    look.shade_ao_strength = 1.0f; // acts out of the sun only
    const float in_sun = h.Render(&leaves).luma();
    look.ao_strength = 1.0f; // the map's quarter
    const float occluded = h.Render(&leaves).luma();
    look.ao_strength = 2.0f; // deepened: 0.25 squared
    const float deep = h.Render(&leaves).luma();
    look.ao_strength = 0.0f;
    look.crown_color = {0.0f, 0.4f, 0.0f};
    look.crown_strength = 1.0f;
    const auto crown = h.Render(&leaves);
    render::EffectsSurfaceMaterial bark = leaves;
    bark.subsurface = h.Texture(0x40000000); // black: no light through it, not a leaf
    const auto trunk = h.Render(&bark);
    look.crown_strength = 0.0f;
    h.sun = sun;
    INFO("open " << open.luma() << ", the shade's in the sun " << in_sun << ", the sun's " << occluded << ", twice "
                 << deep);
    CHECK(std::fabs(in_sun - open.luma()) < 2.0f);
    CHECK(occluded < 0.65f * open.luma());
    CHECK(deep < 0.65f * occluded);
    INFO("crown r " << crown.r << " g " << crown.g << ", trunk r " << trunk.r << " g " << trunk.g);
    CHECK(crown.r < 0.3f * crown.g);
    CHECK(trunk.r > 0.5f * trunk.g);

    // A leaf seen from its back is lit as the side towards the viewer.
    h.to_sun = {0.5f, 0.3f, -1.0f}; // on the camera's side
    const float front = h.Render(&leaves).luma();
    h.normal = {0.0f, 0.0f, 1.0f};
    const float back = h.Render(&leaves).luma(), bark_back = h.Render(&bark).luma();
    leaves.two_sided = true; // its shadow is then looked up on the viewer's side too
    const float two_sided = h.Render(&leaves).luma();
    h.normal = {0.0f, 0.0f, -1.0f};
    INFO("front " << front << ", back " << back << ", two-sided " << two_sided << ", the bark's back " << bark_back);
    CHECK(back > bark_back + 5.0f);
    CHECK(two_sided > 0.9f * front);
}

TEST_CASE("a tree's mip bias moves its albedo's lookup to a coarser level")
{
    Harness &h = harness();
    h.Settle(2);
    shim::Texture2D *const albedo = h.albedo;
    h.albedo = h.Mipped(0xFFFFFFFF, 0xFF000000); // white at level 0, black below: the quad shows level 0
    render::EffectsFoliageLook look{.ao_strength = 0.0f};
    const render::EffectsSurfaceMaterial tree{.foliage = &look, .subsurface = h.Texture(0xFFFFFFFF)};
    const float level_0 = h.Render(&tree).luma();
    look.mip_bias = 12.0f;
    const float coarse = h.Render(&tree).luma();
    h.albedo = albedo;
    INFO("bias 0 " << level_0 << ", bias 12 " << coarse);
    CHECK(coarse < 0.3f * level_0);
}

TEST_CASE("the second texture's baked light multiplies each channel as light, five times, when the material says so")
{
    Harness &h = harness();
    h.Settle(2);
    const float sun = h.sun;
    h.sun = 0.0f; // the ambient alone, low: the picture stays proportional to the light's square root
    shim::Texture2D *const albedo = h.albedo;
    h.albedo = h.Texture(0xFF808080);
    const render::EffectsSurfaceMaterial plain{};
    render::EffectsSurfaceMaterial baked{.occlusion_uv1 = true};
    const Mean without = h.Render(&plain);
    h.second = h.Texture(0xFFFFFFFF); // linear 1 x 5: sqrt 5 of the picture
    const Mean white = h.Render(&baked);
    const Mean ignored = h.Render(&plain);
    h.second = h.Texture(0xFF7C7C00); // R, G sRGB 0.486 = linear 0.2 x 5 = 1; B 0
    const Mean yellow = h.Render(&baked);
    h.second = nullptr;
    h.albedo = albedo;
    h.sun = sun;
    INFO("none " << without.luma() << ", white " << white.luma() << ", not the material's " << ignored.luma()
                 << ", texel (0.486, 0.486, 0): " << yellow.r << " " << yellow.g << " " << yellow.b << " of "
                 << without.r << " " << without.g << " " << without.b);
    CHECK(std::fabs(ignored.luma() - without.luma()) < 1.0f);
    CHECK(white.luma() > 2.0f * without.luma());
    CHECK(white.luma() < 2.5f * without.luma());
    CHECK(std::fabs(yellow.r - without.r) < 4.0f);
    CHECK(std::fabs(yellow.g - without.g) < 4.0f);
    CHECK(yellow.b < 0.1f * without.b);
}

TEST_CASE("the light is the scene environment's; a higher exposure is brighter")
{
    Harness &h = harness();
    h.Settle(2);
    const render::EffectsSurfaceMaterial matte{};
    const Mean one = h.Render(&matte);
    h.exposure = 2.0f;
    const Mean two = h.Render(&matte);
    h.exposure = 1.0f;
    // The environment's direct light stronger, the device's light the same.
    h.sun_scale = 3.0f;
    const Mean stronger = h.Render(&matte);
    h.sun_scale = 1.0f;
    INFO("the environment's sun x3 " << stronger.luma());
    CHECK(stronger.luma() > one.luma() + 10.0f);
    INFO("exposure 1 " << one.luma() << ", 2 " << two.luma());
    CHECK(two.luma() > one.luma() + 10.0f);
}

namespace
{
constexpr uint32_t kRed = 0xFFC02020, kGreen = 0xFF20C020, kBlue = 0xFF2020C0;

// The layers of `albedo` (r, g, b; empty: none) and of `normal`, drawn by `mask` over the harness's albedo.
render::EffectsSurfaceMaterial Layered(const std::shared_ptr<render::EffectsLayerSet> &set, shim::Texture2D *mask)
{
    render::EffectsSurfaceMaterial material;
    material.layers = set.get();
    material.layer_mask = mask;
    return material;
}

std::shared_ptr<render::EffectsLayerSet> Layers(const std::array<std::string, 3> &albedo,
                                                const std::array<std::string, 3> &normal = {})
{
    return render::MakeEffectsLayerSet({albedo, std::array<std::string, 3>{}, normal}, 0);
}

bool Dominant(const Mean &m, float Mean::*channel)
{
    const float others = channel == &Mean::r   ? std::max(m.g, m.b)
                         : channel == &Mean::g ? std::max(m.r, m.b)
                                               : std::max(m.r, m.g);
    return m.*channel > others + 30.0f;
}
} // namespace

TEST_CASE("a layered material: the mask picks the layers, b over g over r over the base, on every preset")
{
    Harness &h = harness();
    h.to_sun = {0.5f, 0.3f, -1.0f};
    const auto set = Layers({SolidLayer("red", kRed), SolidLayer("green", kGreen), SolidLayer("blue", kBlue)});
    for (const int preset : {2, 0})
    {
        INFO("preset " << preset);
        h.Settle(preset);
        const render::EffectsSurfaceMaterial plain{};
        const Mean base = h.Render(&plain);
        const Mean none = h.RenderLayered(Layered(set, h.Texture(0xFF000000, true)));
        CHECK(std::fabs(none.luma() - base.luma()) < 2.0f);
        CHECK(Dominant(h.RenderLayered(Layered(set, h.Texture(0xFFFF0000, true))), &Mean::r));
        CHECK(Dominant(h.RenderLayered(Layered(set, h.Texture(0xFF00FF00, true))), &Mean::g));
        CHECK(Dominant(h.RenderLayered(Layered(set, h.Texture(0xFF0000FF, true))), &Mean::b));
        CHECK(Dominant(h.RenderLayered(Layered(set, h.Texture(0xFFFFFFFF, true))), &Mean::b));
        CHECK(Dominant(h.RenderLayered(Layered(set, h.Texture(0xFFFFFF00, true))), &Mean::g));
    }
}

TEST_CASE("overlapping mask weights share the layers among themselves and leave the base nothing")
{
    Harness &h = harness();
    h.to_sun = {0.5f, 0.3f, -1.0f};
    h.Settle(2);
    const auto set = Layers({SolidLayer("red", kRed), SolidLayer("green", kGreen), SolidLayer("blue", kBlue)});
    const Mean red = h.RenderLayered(Layered(set, h.Texture(0xFFFF0000, true)));
    const Mean green = h.RenderLayered(Layered(set, h.Texture(0xFF00FF00, true)));
    // r = g = 0.5: the layers cover all of it, r (1 - g) to g, i.e. a third and two thirds; no grey base.
    const Mean both = h.RenderLayered(Layered(set, h.Texture(0xFF808000, true)));
    INFO("red " << red.r << " " << red.g << " " << red.b << ", green " << green.r << " " << green.g << " " << green.b
                << ", r = g = 0.5: " << both.r << " " << both.g << " " << both.b);
    // The picture holds the square root of the light: the shares add in squares.
    const auto mixed = [](float r, float g) { return std::sqrt(r * r / 3.0f + 2.0f * g * g / 3.0f); };
    CHECK(std::fabs(both.r - mixed(red.r, green.r)) < 0.06f * both.r + 2.0f);
    CHECK(std::fabs(both.g - mixed(red.g, green.g)) < 0.06f * both.g + 2.0f);
    CHECK(std::fabs(both.b - mixed(red.b, green.b)) < 0.06f * both.b + 2.0f);
}

TEST_CASE("a layered material's mask lies on the second texture coordinates")
{
    Harness &h = harness();
    h.Settle(2);
    const auto set = Layers({SolidLayer("red", kRed), std::string(), std::string()});
    // The r layer on the mask's right half; the first coordinates shifted by half the texture put it on the left.
    const render::EffectsSurfaceMaterial material =
        Layered(set, h.Texture([](uint32_t x, uint32_t) { return x < 2 ? 0xFF000000u : 0xFFFF0000u; }, true));
    h.uv0_shift = 0.5f;
    h.columns = {12, 20};
    const Mean left = h.RenderLayered(material);
    h.columns = {44, 52};
    const Mean right = h.RenderLayered(material);
    h.columns = {kSize / 4, 3 * kSize / 4};
    h.uv0_shift = 0.0f;
    INFO("left " << left.r << " " << left.g << ", right " << right.r << " " << right.g);
    CHECK(Dominant(right, &Mean::r));
    CHECK_FALSE(Dominant(left, &Mean::r));
}

TEST_CASE("a layered material multiplies the model's own stage 1 as every material does")
{
    Harness &h = harness();
    h.Settle(2);
    const auto set = Layers({SolidLayer("red", kRed), std::string(), std::string()});
    shim::Texture2D *const albedo = h.albedo;
    h.albedo = h.Texture(0xFF808080);
    render::EffectsSurfaceMaterial material = Layered(set, h.Texture(0xFF000000, true)); // the base alone
    const Mean without = h.RenderLayered(material);
    material.occlusion_uv1 = true;
    h.second = h.Texture(0xFF7C7C00); // R, G x 1, B x 0
    const Mean yellow = h.RenderLayered(material);
    h.second = nullptr;
    h.albedo = albedo;
    INFO("without " << without.r << " " << without.g << " " << without.b << ", stage 1 (0.486, 0.486, 0): " << yellow.r
                    << " " << yellow.g << " " << yellow.b);
    CHECK(std::fabs(yellow.g - without.g) < 4.0f);
    CHECK(yellow.b < 0.1f * without.b);
}

TEST_CASE("each layer tiles by its own factor")
{
    Harness &h = harness();
    h.Settle(2);
    // Black on the texture's left half, white on its right.
    const auto set = Layers({LayerFile("stripes", [](uint32_t x, uint32_t) { return x ? 0xFFFFFFFF : 0xFF000000; }),
                             std::string(), std::string()});
    render::EffectsSurfaceMaterial material = Layered(set, h.Texture(0xFFFF0000, true));
    const auto halves = [&] {
        h.columns = {4, 28};
        const Mean left = h.RenderLayered(material);
        h.columns = {36, 60};
        const Mean right = h.RenderLayered(material);
        h.columns = {kSize / 4, 3 * kSize / 4};
        return std::pair{left.luma(), right.luma()};
    };
    const auto [left1, right1] = halves();
    INFO("tiling 1: " << left1 << " | " << right1);
    CHECK(right1 > left1 + 80.0f);
    material.layer_tiling = {1.0f, 2.0f, 1.0f, 1.0f};
    const auto [left2, right2] = halves();
    INFO("tiling 2: " << left2 << " | " << right2);
    CHECK(std::fabs(right2 - left2) < 20.0f);
    CHECK(left2 > left1 + 30.0f);
}

TEST_CASE("each layer leans the light by its own normal map, on «Средняя» and «Высокая» only")
{
    Harness &h = harness();
    h.to_sun = {0.8f, 0.0f, -0.6f}; // low on the picture's right
    const std::string grey = SolidLayer("grey", 0xFFB4B4B4);
    const auto set = Layers({grey, grey, grey}, {SolidLayer("towards", Leaning(0.6f)), std::string(), std::string()});
    for (const int preset : {2, 1, 0})
    {
        INFO("preset " << preset);
        h.Settle(preset);
        render::EffectsSurfaceMaterial material = Layered(set, h.Texture(0xFF000000, true));
        material.normal = h.Texture(Leaning(0.0f), true);
        const Mean flat = h.RenderLayered(material);
        material.layer_mask = h.Texture(0xFFFF0000, true);
        const Mean leaning = h.RenderLayered(material);
        material.layer_mask = h.Texture(0xFF00FF00, true); // the g layer has no normal map: the base's
        const Mean other = h.RenderLayered(material);
        INFO("flat " << flat.luma() << ", r layer " << leaning.luma() << ", g layer " << other.luma());
        // Within the layers' DXT1 grey against the base's A8R8G8B8 one.
        CHECK(std::fabs(other.luma() - flat.luma()) < 3.0f);
        if (preset > 0)
            CHECK(leaning.luma() > flat.luma() + 8.0f);
        else
            CHECK(std::fabs(leaning.luma() - flat.luma()) < 3.0f);
    }
}

TEST_CASE("a layer whose file is missing draws the base")
{
    Harness &h = harness();
    h.to_sun = {0.5f, 0.3f, -1.0f};
    h.Settle(2);
    const std::string missing = (std::filesystem::temp_directory_path() / "storm_materials_check_none.dds").string();
    const auto set = Layers({SolidLayer("red", kRed), missing, SolidLayer("blue", kBlue)});
    const render::EffectsSurfaceMaterial plain{};
    const Mean base = h.Render(&plain);
    const Mean green = h.RenderLayered(Layered(set, h.Texture(0xFF00FF00, true)));
    INFO("base " << base.luma() << ", missing layer " << green.luma());
    CHECK(std::fabs(green.luma() - base.luma()) < 2.0f);
    CHECK(Dominant(h.RenderLayered(Layered(set, h.Texture(0xFFFF0000, true))), &Mean::r));
}

namespace
{
// A painting of the colour files `slots`, flat, rough and open, by projection as EffectsPaintedGround, and a road's.
struct Painted
{
    render::EffectsPaintedGround ground;
    render::EffectsSurfaceMaterial material;

    Painted(std::vector<std::string> slots, uint8_t first_world, uint8_t first_triplanar, const std::string &road = {},
            const std::string &mask = {})
    {
        const std::string flat = LayerFile("painted_flat", [](uint32_t, uint32_t) { return 0xFF8080FFu; }, true);
        for (const std::string &slot : slots)
        {
            ground.colour.push_back({slot, {}});
            ground.normal.push_back({flat, {}});
        }
        ground.first_world = first_world;
        ground.first_triplanar = first_triplanar;
        ground.first_road = uint8_t(slots.size());
        ground.scale.fill(1.0f);
        if (!road.empty())
        {
            ground.colour.push_back({road, mask});
            ground.normal.push_back({flat, {}});
        }
        ground.maps = render::MakeEffectsPaintedMaps(ground, 0);
        material.painted = &ground;
    }
};

std::string Slot(const std::string &name, uint32_t argb)
{
    return LayerFile("slot_" + name, [argb](uint32_t, uint32_t) { return argb; }, true);
}
constexpr uint32_t kMiddle = 0x80FFFFFF; // the height of a slot's colour
} // namespace

TEST_CASE("a painted ground draws each slot by its weight, on every preset")
{
    Harness &h = harness();
    h.to_sun = {0.5f, 0.3f, -1.0f};
    Painted painted({Slot("red", kRed & kMiddle), Slot("green", kGreen & kMiddle), Slot("blue", kBlue & kMiddle)}, 3,
                    3);
    std::array<uint8_t, 3> weights{};
    h.paint = [&](glm::vec2, render::PaintedVertex &v) {
        v.weights = weights;
        v.slots = {0x10, 0x22}; // red, green, blue, blue
    };
    for (const int preset : {2, 1, 0})
    {
        INFO("preset " << preset);
        h.Settle(preset);
        weights = {255, 0, 0};
        const Mean red = h.RenderLayered(painted.material);
        CHECK(Dominant(red, &Mean::r));
        weights = {0, 255, 0};
        const Mean green = h.Render(&painted.material);
        CHECK(Dominant(green, &Mean::g));
        weights = {0, 0, 255};
        CHECK(Dominant(h.Render(&painted.material), &Mean::b));
        weights = {0, 0, 0}; // the fourth has the rest
        CHECK(Dominant(h.Render(&painted.material), &Mean::b));
        weights = {128, 127, 0};
        const Mean both = h.Render(&painted.material);
        // The picture holds the square root of the light.
        CHECK(std::fabs(both.r - std::sqrt((red.r * red.r + green.r * green.r) / 2.0f)) < 0.06f * both.r + 2.0f);
        CHECK(std::fabs(both.g - std::sqrt((red.g * red.g + green.g * green.g) / 2.0f)) < 0.06f * both.g + 2.0f);
    }
    h.paint = nullptr;
}

TEST_CASE("a painted ground's higher slot shows over the lower one by the height's strength")
{
    Harness &h = harness();
    h.Settle(2);
    Painted painted({Slot("high_red", kRed), Slot("low_green", kGreen & 0x00FFFFFF)}, 2, 2);
    h.paint = [](glm::vec2, render::PaintedVertex &v) {
        v.weights = {128, 127, 0};
        v.slots = {0x10, 0x00};
    };
    const Mean even = h.RenderLayered(painted.material);
    painted.ground.height_strength = 1.0f;
    const Mean high = h.Render(&painted.material);
    h.paint = nullptr;
    INFO("even " << even.r << " " << even.g << ", by height " << high.r << " " << high.g);
    CHECK(std::fabs(even.r - even.g) < 15.0f);
    CHECK(Dominant(high, &Mean::r));
}

TEST_CASE("a painted ground's slots lie on the model's coordinates and on the world's planes, its x mirrored")
{
    Harness &h = harness();
    h.Settle(2);
    // Black on the texture's left half, white on its right.
    const std::string stripes =
        LayerFile("painted_stripes", [](uint32_t x, uint32_t) { return x ? 0x80FFFFFF : 0x80000000; }, true);
    Painted painted({stripes, stripes}, 1, 1);
    painted.ground.scale = {1.0f, 0.25f};
    uint8_t layer = 0;
    h.paint = [&](glm::vec2, render::PaintedVertex &v) {
        v.weights = {255, 0, 0};
        v.slots = {uint8_t(layer * 0x11), uint8_t(layer * 0x11)};
    };
    const auto halves = [&] {
        h.columns = {4, 28};
        const Mean left = h.RenderLayered(painted.material);
        h.columns = {36, 60};
        const Mean right = h.Render(&painted.material);
        h.columns = {kSize / 4, 3 * kSize / 4};
        return std::pair{left.luma(), right.luma()};
    };
    const auto [uv_left, uv_right] = halves();
    layer = 1; // the plane the quad lies in, 4 m to the repeat: its middle, x 0, is the texture's edge
    const auto [world_left, world_right] = halves();
    h.paint = nullptr;
    INFO("model " << uv_left << " | " << uv_right << ", world " << world_left << " | " << world_right);
    CHECK(uv_right > uv_left + 80.0f);
    CHECK(world_left > world_right + 80.0f);
}

TEST_CASE("a road covers the painted ground, fading over its edge and where its mask is black")
{
    Harness &h = harness();
    h.Settle(2);
    const std::string green = Slot("green", kGreen & kMiddle), red = Slot("red", kRed & kMiddle);
    Painted whole({green}, 1, 1, red, SolidLayer("mask_white", 0xFFFFFFFF));
    Painted holed({green}, 1, 1, red, SolidLayer("mask_black", 0xFF000000));
    uint8_t roads = 1;
    h.paint = [&](glm::vec2 at, render::PaintedVertex &v) {
        v.weights = {255, 0, 0};
        v.roads = roads;
        v.fade = v.under_fade = 102; // a fifth of the width
        v.road = v.under = {at.x, at.y};
    };
    const auto across = [&](Painted &painted) {
        h.columns = {1, 3};
        const Mean edge = h.RenderLayered(painted.material);
        h.columns = {kSize / 4, 3 * kSize / 4};
        return std::pair{edge, h.Render(&painted.material)};
    };
    for (const uint8_t which : {uint8_t(1), uint8_t(16)}) // the upper road, the lower one
    {
        INFO("roads " << int(which));
        roads = which;
        const auto [edge, middle] = across(whole);
        CHECK(Dominant(middle, &Mean::r));
        CHECK(Dominant(edge, &Mean::g));
    }
    CHECK(Dominant(across(holed).second, &Mean::g));
    roads = 0;
    CHECK(Dominant(across(whole).second, &Mean::g));
    h.paint = nullptr;
}

TEST_CASE("a painted ground's normal map leans the light, on «Средняя» and «Высокая» only")
{
    Harness &h = harness();
    h.to_sun = {0.8f, 0.0f, -0.6f};
    Painted painted({Slot("grey", 0x80B4B4B4)}, 1, 1);
    Painted leaning = painted;
    leaning.ground.normal[0].file =
        LayerFile("painted_leaning", [](uint32_t, uint32_t) { return Leaning(0.6f); }, true);
    leaning.ground.maps = render::MakeEffectsPaintedMaps(leaning.ground, 0);
    leaning.material.painted = &leaning.ground;
    h.paint = [](glm::vec2, render::PaintedVertex &v) { v.weights = {255, 0, 0}; };
    for (const int preset : {2, 1, 0})
    {
        h.Settle(preset);
        const Mean flat = h.RenderLayered(painted.material);
        const Mean lit = h.RenderLayered(leaning.material);
        INFO("preset " << preset << ": flat " << flat.luma() << ", leaning " << lit.luma());
        if (preset > 0)
            CHECK(lit.luma() > flat.luma() + 8.0f);
        else
            CHECK(std::fabs(lit.luma() - flat.luma()) < 1.0f);
    }
    h.Settle(2);
    h.paint = nullptr;
    h.to_sun = {0.5f, 0.3f, -1.0f};
}

TEST_CASE("a painted ground with a map that cannot be read draws the model's own material")
{
    Harness &h = harness();
    h.Settle(2);
    const render::EffectsSurfaceMaterial plain{};
    const Mean own = h.Render(&plain);
    const std::string missing = (std::filesystem::temp_directory_path() / "storm_materials_check_none.dds").string();
    Painted painted({Slot("red", kRed & kMiddle), missing}, 2, 2);
    h.paint = [](glm::vec2, render::PaintedVertex &v) { v.weights = {255, 0, 0}; };
    const Mean drawn = h.RenderLayered(painted.material);
    h.paint = nullptr;
    INFO("own " << own.luma() << ", drawn " << drawn.r << " " << drawn.g << " " << drawn.b);
    CHECK(std::fabs(drawn.luma() - own.luma()) < 2.0f);
    CHECK_FALSE(Dominant(drawn, &Mean::r));
}

TEST_CASE("an array asked for by one draw is made, and no longer pending, though no draw asks for it again")
{
    Harness &h = harness();
    h.to_sun = {0.5f, 0.3f, -1.0f};
    h.Settle(2);
    const auto set = Layers({SolidLayer("once_red", kRed), SolidLayer("once_green", kGreen), {}});
    const render::EffectsSurfaceMaterial layered = Layered(set, h.Texture(0xFFFF0000, true));
    h.Render(&layered);
    // The scene goes on without the material (its model went out of view): the reveal must not wait for it.
    const render::EffectsSurfaceMaterial plain{};
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (effects::LayerArraysPending() && std::chrono::steady_clock::now() < deadline)
    {
        SDL_Delay(2);
        h.Render(&plain);
    }
    REQUIRE(effects::LayerArraysPending() == 0);
    CHECK(Dominant(h.Render(&layered), &Mean::r));
}

TEST_CASE("a puddle lies over its ground where its bed passes the wetness's threshold")
{
    Harness &h = harness();
    h.Settle(2);
    h.normal = {0.0f, 1.0f, 0.0f}; // flat ground, open to the sky: the place's wetness in full
    h.clear = 0xFFFFFFFF;
    h.blended = true;
    // Beds of 0.9 and 0.5 (the mask through the game's square root), the water still.
    render::EffectsSurfaceMaterial deep{.puddle_mask = h.Texture(0xFFCFCFCF, true),
                                        .puddle_normal = h.Texture(0xFF8080FF, true)};
    render::EffectsSurfaceMaterial shallow{.puddle_mask = h.Texture(0xFF404040, true),
                                           .puddle_normal = deep.puddle_normal};
    h.wetness = 0.0f;
    CHECK(h.Render(&deep).luma() > 250.0f); // dry: nothing of it
    // 0.15: the threshold is at 0.71 of the bed. The deep bed is under water, the shallow one not yet.
    h.wetness = 0.15f;
    const float under = h.Render(&deep).luma(), above = h.Render(&shallow).luma();
    CHECK(under < 150.0f);
    CHECK(above > 250.0f);
    // Soaked: the threshold is at 0.01, both are under water.
    h.wetness = 1.0f;
    CHECK(h.Render(&shallow).luma() < 150.0f);
    h.wetness = 0.0f;
    h.normal = {0.0f, 0.0f, -1.0f};
    h.clear = 0xFF000000;
    h.blended = false;
}

TEST_CASE("the wind bends a plant's marked vertices and leaves the unmarked ones where they are")
{
    Harness &h = harness();
    h.Settle(2);
    h.columns = {0, kSize}; // the whole width: a quad blown along x uncovers one side
    h.wind = 18.0f;         // full strength
    const render::EffectsSway plant{.kind = render::EffectsSway::Kind::Plant};
    const render::EffectsSurfaceMaterial material{};
    // The second texture coordinates' v runs 0..1 down the quad: its lower half is high on the leaf.
    h.color = 0xFF000000; // no mark: still
    const float rest = h.Render(&material).luma();
    h.sway = &plant;
    CHECK(h.Render(&material).luma() == rest);
    h.color = 0xFFFF0000; // R: a palm's moving part
    CHECK(h.Render(&material).luma() != rest);
    h.sway = nullptr;
    h.color = 0xFFFFFFFF;
    h.wind = 0.0f;
    h.columns = {kSize / 4, 3 * kSize / 4};
}

TEST_CASE("an instanced draw places the quad once per record, every record where it says")
{
    Harness &h = harness();
    h.Settle(2);
    // Three records, each the quad at a quarter of its width: the picture's first, second and last quarters (x -2..-1,
    // -1..0 and 1..2 of the camera's -2..2), the third left empty. Records of a draw's mesh: render/instances.hpp.
    const std::vector<glm::vec4> records = {{0.25f, 0.f, 0.f, -1.5f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f},
                                            {0.25f, 0.f, 0.f, -0.5f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f},
                                            {0.25f, 0.f, 0.f, 1.5f},  {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}};
    const std::shared_ptr<render::InstanceBuffer> buffer = render::MakeInstanceBuffer(3);
    render::UpdateInstanceBuffer(*buffer, records);
    render::EffectsInstances instances{.kind = render::EffectsInstances::Kind::Mesh,
                                       .buffer = buffer.get(),
                                       .count = 3,
                                       .center = {0.f, 0.f, 5.f},
                                       .radius = 4.f};
    instances.band = {.near_heights = 0.f, .far_heights = 100.f, .near_cap = 100.f, .far_cap = 100.f, .height = 1.f};
    h.instances = &instances;
    const render::EffectsSurfaceMaterial matte{};
    float quarters[4];
    for (uint32_t q = 0; q < 4; ++q)
    {
        h.columns = {q * kSize / 4 + 2, (q + 1) * kSize / 4 - 2};
        quarters[q] = h.Render(&matte).luma();
    }
    INFO("quarters " << quarters[0] << " " << quarters[1] << " " << quarters[2] << " " << quarters[3]);
    CHECK(quarters[0] > 20.0f);
    CHECK(quarters[1] > 20.0f);
    CHECK(quarters[2] < 2.0f);
    CHECK(quarters[3] > 20.0f);

    // Mirrored, the quad still faces the camera; turned about the view's axis it lies across the whole width.
    render::UpdateInstanceBuffer(
        *buffer, std::vector<glm::vec4>{{-0.25f, 0.f, 0.f, -1.5f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}});
    instances.count = 1;
    h.columns = {2, kSize / 4 - 2};
    const float mirrored = h.Render(&matte).luma();
    render::UpdateInstanceBuffer(
        *buffer, std::vector<glm::vec4>{{0.f, -1.f, 0.f, 0.f}, {0.25f, 0.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}});
    h.columns = {kSize / 2 + 2, 3 * kSize / 4 - 2};
    const float across = h.Render(&matte).luma();
    INFO("mirrored " << mirrored << ", across " << across);
    CHECK(std::fabs(mirrored - quarters[0]) < 2.0f);
    CHECK(across > 5.0f);
    h.instances = nullptr;
    h.columns = {kSize / 4, 3 * kSize / 4};
}

TEST_CASE("the depth pre-pass lays an instanced draw cut by its alpha and leaves the picture as it is")
{
    Harness &h = harness();
    h.Settle(2); // the post passes, which the draws are counted with
    // Two records, the far one first: the near one's holes show it and, through its own, the clear colour.
    const std::shared_ptr<render::InstanceBuffer> buffer = render::MakeInstanceBuffer(3);
    render::UpdateInstanceBuffer(*buffer, std::vector<glm::vec4>{{1.f, 0.f, 0.f, 0.3f},
                                                                 {0.f, 1.f, 0.f, 0.2f},
                                                                 {0.f, 0.f, 1.f, 2.f},
                                                                 {1.f, 0.f, 0.f, 0.f},
                                                                 {0.f, 1.f, 0.f, 0.f},
                                                                 {0.f, 0.f, 1.f, 0.f}});
    render::EffectsInstances instances{.kind = render::EffectsInstances::Kind::Mesh,
                                       .buffer = buffer.get(),
                                       .count = 2,
                                       .center = {0.f, 0.f, 6.f},
                                       .radius = 4.f};
    instances.band = {
        .near_heights = 0.f, .far_heights = 100.f, .near_cap = 100.f, .far_cap = 100.f, .height = 1.f, .share = 0.1f};
    shim::Texture2D *const plain = h.albedo;
    h.albedo =
        h.Texture([](uint32_t x, uint32_t y) { return (x + y) % 2 ? 0x00404040u : 0xFF40C080u + x * 0x300000u; });
    h.instances = &instances;
    h.cut = true;
    const render::EffectsSurfaceMaterial matte{};
    for (const int msaa : {4, 1})
    {
        std::vector<uint32_t> pictures[2];
        uint32_t draws[2] = {};
        for (const int prepass : {0, 1})
        {
            render::ConfigureEffects(2, {{"fx_msaa", msaa}, {"fx_dither", 0}, {"fx_depth_prepass", prepass}});
            // A scene draw waits for its pipeline, and a frame read back has passes, so pipelines, of its own.
            for (h.read = false;; h.read = true)
            {
                // The fewest of the last frames: one that makes something for later frames has draws of its own.
                uint32_t fewest = UINT32_MAX;
                for (int frame = 0; frame < 40 || render::CurrentEffects().pending || bgfx::getVkPipelinesPending() > 0;
                     ++frame)
                {
                    h.Render(&matte);
                    SDL_Delay(5);
                    fewest = frame < 30 ? UINT32_MAX : std::min(fewest, uint32_t(bgfx::getStats()->numDraw));
                }
                if (h.read)
                    break;
                draws[prepass] = fewest;
            }
            pictures[prepass] = h.shown;
        }
        INFO("fx_msaa " << msaa << ": " << draws[0] << " draws without the pre-pass, " << draws[1] << " with it");
        CHECK(draws[1] == draws[0] + 1);
        CHECK(pictures[1] == pictures[0]);
        // Something of all three is there: the near quad, the far one in its holes, the clear colour in both's.
        std::sort(pictures[0].begin(), pictures[0].end());
        CHECK(std::unique(pictures[0].begin(), pictures[0].end()) - pictures[0].begin() > 3);
    }
    h.cut = false;
    h.instances = nullptr;
    h.albedo = plain;
    h.Settle(2);
}

TEST_CASE("a vertex occlusion darkens the ambient by the second texture coordinates' u")
{
    Harness &h = harness();
    h.Settle(2);
    h.sun = 0.0f; // the ambient alone
    render::EffectsSurfaceMaterial material{};
    material.vertex_occlusion = true;
    // u runs 0..1 along the picture's x: the left quarter is nearly occluded, the right one hardly.
    h.columns = {2, kSize / 4 - 2};
    const float left = h.Render(&material).luma();
    h.columns = {3 * kSize / 4 + 2, kSize - 2};
    const float right = h.Render(&material).luma();
    material.vertex_occlusion = false;
    const float plain = h.Render(&material).luma();
    INFO("left " << left << ", right " << right << ", without " << plain);
    CHECK(left < 0.5f * right);
    CHECK(std::fabs(right - plain) < 0.25f * plain);
    h.sun = 0.8f;
    h.columns = {kSize / 4, 3 * kSize / 4};
}

TEST_CASE("a two-sided material lights a back face as the side the viewer sees")
{
    Harness &h = harness();
    h.Settle(2);
    h.to_sun = {0.5f, 0.3f, -1.0f}; // on the camera's side
    render::EffectsSurfaceMaterial material{};
    const float front = h.Render(&material).luma();
    h.normal = {0.0f, 0.0f, 1.0f}; // the quad's back towards the camera
    const float back = h.Render(&material).luma();
    material.two_sided = true;
    const float two_sided = h.Render(&material).luma();
    h.normal = {0.0f, 0.0f, -1.0f};
    INFO("front " << front << ", back " << back << ", back of a two-sided one " << two_sided);
    CHECK(back < 0.6f * front);
    CHECK(std::fabs(two_sided - front) < 0.1f * front);
}

TEST_CASE("an atlas albedo is read in its region of the texture")
{
    Harness &h = harness();
    h.Settle(2);
    shim::Texture2D *const albedo = h.albedo;
    h.albedo = h.Texture([](uint32_t x, uint32_t) { return x < 2 ? 0xFF000000 : 0xFFFFFFFF; }); // black | white
    render::EffectsSurfaceMaterial material{};
    h.columns = {4, 28};
    const float whole = h.Render(&material).luma();
    material.albedo_uv = {0.5f, 1.0f, 0.5f, 0.0f}; // the right half of the texture over the whole quad
    const float region = h.Render(&material).luma();
    h.columns = {kSize / 4, 3 * kSize / 4};
    h.albedo = albedo;
    INFO("the quad's left, the whole texture " << whole << ", its right half " << region);
    CHECK(region > whole + 80.0f);
}

TEST_CASE("a layered material is opaque whatever its vertices' alpha: a sea floor's falls to 0 under the water")
{
    Harness &h = harness();
    h.Settle(2);
    const auto set = Layers({SolidLayer("red", kRed), SolidLayer("green", kGreen), SolidLayer("blue", kBlue)});
    const render::EffectsSurfaceMaterial material = Layered(set, h.Texture(0xFF000000, true));
    h.blended = true;
    const float opaque = h.RenderLayered(material).luma();
    h.color = 0x00FFFFFF;
    const float faded = h.Render(&material).luma();
    h.color = 0xFFFFFFFF;
    h.blended = false;
    INFO("alpha 1: " << opaque << ", alpha 0: " << faded);
    CHECK(opaque > 40.0f);
    CHECK(std::fabs(faded - opaque) < 1.0f);
}

TEST_CASE("the sea wets a shore material: at its still level the albedo darkens by the game's numbers")
{
    Harness &h = harness();
    h.Settle(2);
    render::EffectsSurfaceMaterial material{.shore_wetness = true};
    h.rows = {kSize / 2 - 1, kSize / 2 + 1};      // y 0: at the level 0 wet through and not under water
    float darkening = 1.0f, wet_roughness = 1.0f; // no film first
    const auto at_level = [&](float level) {
        render::EffectsSeaFrame frame;
        frame.shore_wetness = render::EffectsShoreWetness{.water_level = level,
                                                          .speed = 12.1f,
                                                          .drying = 10.0f,
                                                          .film_drying = 10.0f,
                                                          .darkening = darkening,
                                                          .roughness = wet_roughness,
                                                          .edge = 0.4f};
        render::SetEffectsSeaFrame(frame);
        return h.Render(&material).luma();
    };
    const glm::vec3 to_sun = h.to_sun;
    h.to_sun = {0.0f, 0.0f, -1.0f}; // behind the camera: its highlight in the picture's middle
    const float dry = at_level(-1000.0f);
    const float wet = at_level(0.0f);
    const float under = at_level(1000.0f);
    darkening = 0.0f;
    wet_roughness = 0.2f;
    const float film = at_level(0.0f);
    const float no_film = at_level(1000.0f);
    render::EffectsSurfaceMaterial unmarked{};
    const float other = h.Render(&unmarked).luma();
    render::SetEffectsSeaFrame({});
    h.to_sun = to_sun;
    h.rows = {kSize / 4, 3 * kSize / 4};
    INFO("above the water " << dry << ", at its level " << wet << ", under it " << under << "; the film alone " << film
                            << " and " << no_film << "; not a shore material " << other);
    // A quarter of the albedo at the level: half of the picture (gamma 2), less the unchanged highlight. Under the
    // water a third of the darkening is left (0.8 of the picture) and no film.
    CHECK(wet < 0.62f * dry);
    CHECK(wet > 0.35f * dry);
    CHECK(under < 0.88f * dry);
    CHECK(under > 0.72f * dry);
    CHECK(std::fabs(film - dry) > 4.0f);
    CHECK(std::fabs(no_film - dry) < 1.0f);
    CHECK(std::fabs(other - dry) < 2.0f);
}

namespace
{
// A place's shallows `level` metres above the world's origin, red dying out the fastest.
render::EffectsSeaFrame Shallows(float level)
{
    render::EffectsSeaFrame frame;
    frame.caustics = render::EffectsCaustics{
        .water_level = level,
        .bed = render::EffectsBedLight{
            .loss = {0.6f, 0.15f, 0.15f}, .limit = 25.0f, .sun = 0.85f, .sky = 1.0f, .caustics = 1.0f}};
    return frame;
}
} // namespace

TEST_CASE("the shallows colour the light on what lies under them, deeper more, on every preset")
{
    Harness &h = harness();
    const render::EffectsSurfaceMaterial floor{};
    for (const int preset : {0, 1, 2})
    {
        h.Settle(preset);
        const Mean dry = h.Render(&floor);
        const auto under = [&](float level, const render::EffectsSurfaceMaterial *material) {
            render::SetEffectsSeaFrame(Shallows(level));
            const Mean mean = h.Render(material);
            render::SetEffectsSeaFrame({});
            return mean;
        };
        const Mean above = under(-10.0f, &floor), shallow = under(3.0f, &floor), deep = under(5.0f, &floor);
        INFO("preset " << preset << ": dry " << dry.r << " " << dry.b << ", above the water " << above.r
                       << ", 3 m under " << shallow.r << " " << shallow.b << ", 5 m under " << deep.r << " " << deep.b);
        CHECK(above.r == Approx(dry.r).margin(1.0f));
        CHECK(shallow.r < 0.75f * dry.r);
        CHECK(shallow.r < 0.75f * shallow.b);
        CHECK(deep.r < 0.8f * shallow.r);
        CHECK(deep.b < shallow.b);
        if (preset == 0)
            continue; // an object without a material is lit per vertex there
        const Mean object = under(3.0f, nullptr);
        CHECK(object.r < 0.75f * object.b);
    }
}

TEST_CASE("a character is wet up to where it waded, and dries after")
{
    Harness &h = harness();
    h.Settle(2);
    render::EffectsSurfaceMaterial body{.characters_wetness = true};
    render::EffectsSeaFrame frame;
    frame.dt = 1.0f; // a second of game time a frame
    frame.characters_wetness = render::EffectsCharactersWetness{
        .speed = 4.0f, .drying = 20.0f, .darkening = 1.5f, .roughness = 0.5f, .edge = 0.1f};
    const auto render_in = [&](float water, int frames) {
        float luma = 0.0f;
        for (int i = 0; i < frames; ++i)
        {
            render::SetEffectsSeaFrame(frame);
            const render::EffectsCharacterWater character{
                .identity = 7, .feet = -1000.0f, .height = 2000.0f, .water = water};
            render::SetEffectsCharacterWater(&character);
            luma = h.Render(&body).luma();
            render::SetEffectsCharacterWater(nullptr);
        }
        return luma;
    };
    const float dry = render_in(-2000.0f, 1);
    const float soaked = render_in(2000.0f, 3);   // under water from head to foot
    const float drying = render_in(-2000.0f, 10); // half of the 20 s drying
    render::SetEffectsSeaFrame({});
    INFO("dry " << dry << ", soaked " << soaked << ", 10 s out of the water " << drying);
    CHECK(soaked < 0.5f * dry); // exp2(-3) of the albedo
    CHECK(drying > soaked + 5.0f);
    CHECK(drying < dry - 5.0f);
}

namespace
{
// The sea height's square: water `height` metres above the still level over the texels x < `wet_columns`, the still
// level (0) over the others.
bgfx::TextureHandle SeaHeightTexture(float height, uint32_t wet_columns)
{
    constexpr uint16_t n = effects::SeaHeight::kSize;
    const bgfx::Memory *texels = bgfx::alloc(uint32_t(n) * n * 2);
    auto *h = reinterpret_cast<uint16_t *>(texels->data);
    for (uint32_t y = 0; y < n; ++y)
        for (uint32_t x = 0; x < n; ++x)
            h[y * n + x] = HalfFromFloat(x < wet_columns ? height : 0.0f);
    return bgfx::createTexture2D(n, n, false, 1, bgfx::TextureFormat::R16F, BGFX_SAMPLER_POINT, texels);
}

// Layer `layer` of the history at texel (x, y): its four heights' wetness (layer k of a quantity: heights 4k..4k+3).
std::array<float, 4> HistoryTexel(Harness &h, bgfx::TextureHandle history, uint8_t layer, uint16_t x, uint16_t y)
{
    const bgfx::TextureHandle copy = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::RGBA16F,
                                                           BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK);
    uint16_t texel[4] = {};
    uint32_t ready = UINT32_MAX;
    h.during = [&](Device &device) {
        const uint16_t view = device.side_view("check shore history copy", copy.idx);
        REQUIRE(view != UINT16_MAX);
        bgfx::TextureRegion from, to;
        from.init(history, x, y, 1, 1);
        from.z = layer;
        from.depth = 1;
        to.init(copy);
        bgfx::blit(view, to, from);
        ready = bgfx::read(to, texel);
    };
    h.Render(nullptr);
    h.during = nullptr;
    for (int frame = 0; frame < 8 && bgfx::frame() < ready; ++frame)
    {
    }
    bgfx::destroy(copy);
    return {FloatFromHalf(texel[0]), FloatFromHalf(texel[1]), FloatFromHalf(texel[2]), FloatFromHalf(texel[3])};
}
} // namespace

TEST_CASE("the shore's wetness history: each height wets where the water reaches it, and dries after")
{
    Harness &h = harness();
    h.Settle(2);
    // Caribbean Legend's numbers (INI/FFTSettings.json).
    const render::EffectsShoreWetness game{
        .speed = 12.1f, .drying = 10.0f, .film_drying = 5.0f, .darkening = 1.0f, .roughness = 0.4f, .edge = 0.4f};
    effects::ShoreWetness wetness;
    bgfx::TextureHandle sea = SeaHeightTexture(0.5f, 128);
    render::EffectsSeaHeight height{.level = 0.0f, .origin_x = -32.0f, .origin_z = -32.0f, .side = 64.0f};
    std::optional<effects::ShoreWetness::History> history;
    uint32_t frame = 0;
    const auto run = [&](int frames, float dt) {
        height.texture = sea.idx;
        for (int i = 0; i < frames; ++i)
        {
            h.during = [&](Device &device) { history = wetness.Update(device, height, game, dt, ++frame); };
            h.Render(nullptr);
        }
        h.during = nullptr;
        REQUIRE(history);
    };
    run(20, 0.05f); // a second of water 0.5 m up
    constexpr uint8_t kFilm = effects::ShoreWetness::kLayers;
    // Heights 0 (layer 0), 0.36 m (5 steps: layer 1, channel 1), 0.43 m (layer 1, channel 2), 1.08 m (layer 3,
    // channel 3).
    const float wet0 = HistoryTexel(h, history->texture, 0, 32, 40)[0];
    const std::array<float, 4> wet1 = HistoryTexel(h, history->texture, 1, 32, 40);
    const float wet3 = HistoryTexel(h, history->texture, 3, 32, 40)[3];
    const float still0 = HistoryTexel(h, history->texture, 0, 200, 40)[0];
    const float still1 = HistoryTexel(h, history->texture, 1, 200, 40)[2];
    INFO("under the water: " << wet0 << " " << wet1[1] << " " << wet3 << "; at the still level beside it: " << still0
                             << " (0.43 m: " << still1 << ")");
    // 0 m and 0.36 m: in contact (soft over the 0.4 m edge); 1.08 m: 0.58 m above the water, none.
    CHECK(wet0 > 0.95f);
    CHECK(wet1[1] > 0.5f);
    CHECK(wet3 < 0.01f);
    // Beside it the surface lies at the still level: its contact at 0 m (half, soft over the edge), none 0.43 m up.
    CHECK(still0 > 0.9f);
    CHECK(still1 < 0.01f);
    // The water gone (still everywhere): 0.43 m up the darkening dries over 10 s, the film over 5 s.
    bgfx::destroy(sea);
    sea = SeaHeightTexture(0.0f, 0);
    const float before = wet1[2];
    run(10, 0.25f); // 2.5 s
    const float drying = HistoryTexel(h, history->texture, 1, 32, 40)[2];
    const float film = HistoryTexel(h, history->texture, kFilm + 1, 32, 40)[2];
    INFO("0.43 m up, 2.5 s later: " << drying << " (from " << before << "), its film " << film);
    CHECK(before > 0.95f);
    CHECK(std::fabs(drying - (before - 0.25f)) < 0.03f);
    CHECK(std::fabs(film - (before - 0.5f)) < 0.03f);
    wetness.Shutdown();
    bgfx::destroy(sea);
}

TEST_CASE("a shore material darkens where the wetness history says the waves wet it, by the game's numbers")
{
    Harness &h = harness();
    h.Settle(2);
    // The still level 1.5 m under the quad's middle: the rows the means take (y -0.5..-1) lie 0.5..1 m above it, in
    // the history's heights (to 1.08 m) and above the resting state's reach (the 0.4 m edge): dry there.
    const render::EffectsShoreWetness game{.water_level = -1.5f,
                                           .speed = 12.1f,
                                           .drying = 10.0f,
                                           .film_drying = 5.0f,
                                           .darkening = 1.0f,
                                           .roughness = 0.4f,
                                           .edge = 0.4f};
    effects::ShoreWetness wetness;
    // Water 2 m up over the square's half x < 0 (the quad spans x -2..2 at z 5): every height there in contact.
    const bgfx::TextureHandle sea = SeaHeightTexture(2.0f, effects::SeaHeight::kSize / 2);
    const render::EffectsSeaHeight height{
        .level = 0.0f, .origin_x = -32.0f, .origin_z = -32.0f, .side = 64.0f, .texture = sea.idx};
    render::EffectsSurfaceMaterial material{.shore_wetness = true};
    effects::Lighting &lighting = effects::Host::instance().lighting();
    const auto halves = [&](bool history) {
        std::array<float, 3> luma{};
        for (int i = 0; i < 20; ++i) // a second at 0.05 s a frame: settled
        {
            render::EffectsSeaFrame frame;
            frame.shore_wetness = game;
            render::SetEffectsSeaFrame(frame);
            h.during = [&](Device &device) {
                const uint32_t now = shim::Context::instance().submitted_frames();
                lighting.set_shore_history(history ? wetness.Update(device, height, game, 0.05f, now)
                                                   : std::optional<effects::ShoreWetness::History>{},
                                           now);
            };
            h.columns = {kSize / 8, 3 * kSize / 8};
            h.rows = {5 * kSize / 8, 3 * kSize / 4};
            luma[0] = h.Render(&material).luma();
            // The wetted half 2..2.5 m above the still level (y 0.5..1): above the history's top, beyond every wave.
            render::SetEffectsSeaFrame(frame);
            h.rows = {kSize / 4, 3 * kSize / 8};
            luma[2] = h.Render(&material).luma();
            h.during = nullptr;
            render::SetEffectsSeaFrame(frame);
            h.columns = {5 * kSize / 8, 7 * kSize / 8};
            h.rows = {5 * kSize / 8, 3 * kSize / 4};
            luma[1] = h.Render(&material).luma();
        }
        h.columns = {kSize / 4, 3 * kSize / 4};
        h.rows = {kSize / 4, 3 * kSize / 4};
        return luma;
    };
    const std::array<float, 3> resting = halves(false);
    const std::array<float, 3> waves = halves(true);
    lighting.set_shore_history(std::nullopt, 0);
    render::SetEffectsSeaFrame({});
    wetness.Shutdown();
    bgfx::destroy(sea);
    INFO("resting state " << resting[0] << " | " << resting[1] << "; with the history, wetted half " << waves[0]
                          << ", dry half " << waves[1] << "; the wetted half above the top " << waves[2] << " (resting "
                          << resting[2] << ")");
    CHECK(std::fabs(resting[0] - resting[1]) < 2.0f);
    CHECK(std::fabs(waves[1] - resting[1]) < 2.0f);
    // Wet 1: a quarter of the albedo (exp2(-2 x darkening)), half of the picture (gamma 2), less the highlight.
    CHECK(waves[0] < 0.62f * waves[1]);
    CHECK(waves[0] > 0.35f * waves[1]);
    // Above the history's top no wetness, however wet its top height is (theirs takes none above a column's top).
    CHECK(std::fabs(waves[2] - resting[2]) < 2.0f);
}

TEST_CASE("the wetness history keeps the still water's band above the waterline between its heights")
{
    // Sand 0.2-0.33 m above the still level, with nothing but the still water (the waves gone): the resting state is
    // wet up there (the contact edge is 0.4 m); the history must settle to it, though it keeps its wetness only at
    // fixed heights. Rows 31-33 of the quad (y 0.03 .. -0.09) with the still level at y -0.3.
    Harness &h = harness();
    h.Settle(2);
    const render::EffectsShoreWetness game{.water_level = -0.3f,
                                           .speed = 12.1f,
                                           .drying = 10.0f,
                                           .film_drying = 10.0f,
                                           .darkening = 1.0f,
                                           .roughness = 0.4f,
                                           .edge = 0.4f};
    effects::ShoreWetness wetness;
    const bgfx::TextureHandle sea = SeaHeightTexture(0.0f, 0);
    const render::EffectsSeaHeight height{
        .level = 0.0f, .origin_x = -32.0f, .origin_z = -32.0f, .side = 64.0f, .texture = sea.idx};
    render::EffectsSurfaceMaterial material{.shore_wetness = true};
    effects::Lighting &lighting = effects::Host::instance().lighting();
    h.rows = {31, 34};
    const auto band = [&](bool history, int frames) {
        float luma = 0.0f;
        for (int i = 0; i < frames; ++i)
        {
            render::EffectsSeaFrame frame;
            frame.shore_wetness = game;
            render::SetEffectsSeaFrame(frame);
            h.during = [&](Device &device) {
                const uint32_t now = shim::Context::instance().submitted_frames();
                lighting.set_shore_history(history ? wetness.Update(device, height, game, 0.02f, now)
                                                   : std::optional<effects::ShoreWetness::History>{},
                                           now);
            };
            luma = h.Render(&material).luma();
        }
        h.during = nullptr;
        return luma;
    };
    const float resting = band(false, 1);
    const float settled = band(true, 500); // 10 s at 0.02 s a step
    lighting.set_shore_history(std::nullopt, 0);
    render::EffectsSeaFrame far_above;
    far_above.shore_wetness = game;
    far_above.shore_wetness->water_level = -1000.0f;
    render::SetEffectsSeaFrame(far_above);
    const float dry = h.Render(&material).luma();
    h.rows = {kSize / 4, 3 * kSize / 4};
    render::SetEffectsSeaFrame({});
    wetness.Shutdown();
    bgfx::destroy(sea);
    INFO("dry " << dry << ", resting state " << resting << ", the history settled " << settled);
    CHECK(resting < 0.8f * dry);
    CHECK(std::fabs(settled - resting) < 0.08f * dry);
}

namespace
{
// A room round the quad (view = world here: the quad at z 5 over x, y -2..2, facing the camera at the origin) whose
// interior light has no ambient (diffuse 0) and no probes, and one window: a skylight over the quad's left part,
// facing down into the room (`facing` false: its corners the other way round, it lights the outside).
struct WindowRoom
{
    fx::InteriorLight light;
    std::vector<glm::vec3> positions;
    std::vector<uint32_t> colors, indices;
    std::vector<std::array<float, 2>> uvs;
    explicit WindowRoom(bool facing, float intensity)
    {
        fx::InteriorLight::Volume &volume = light.volumes.emplace_back();
        volume.box.center = {0.0f, 0.0f, 5.0f};
        volume.box.size = {12.0f, 12.0f, 12.0f};
        volume.blend_distance = 0.5f;
        for (fx::InteriorLight::Settings &settings : volume.periods)
            settings.diffuse = settings.exposure_ev = 0.0f;
        fx::InteriorLight::Window w;
        w.corners = {glm::vec3(-2.0f, 2.5f, 3.5f), glm::vec3(-1.0f, 2.5f, 3.5f), glm::vec3(-1.0f, 2.5f, 4.5f),
                     glm::vec3(-2.0f, 2.5f, 4.5f)};
        if (!facing)
            std::swap(w.corners[1], w.corners[3]);
        light.windows = {w};
        light.window_day = {intensity, 12.0f};
        light.window_night = {0.0f, 12.0f};
        positions = {{-2, -2, 5}, {2, -2, 5}, {2, 2, 5}, {-2, 2, 5}};
        colors.assign(4, 0xFF808080);
        uvs.assign(4, {0.0f, 0.0f});
        indices = {0, 1, 2, 0, 2, 3};
    }
    void Set() const
    {
        render::EffectsLocationGeometry g;
        g.name = "window room";
        g.positions = positions;
        g.colors = colors;
        g.uvs = uvs;
        g.indices = indices;
        g.interior = true;
        g.room_lo = {-6.0f, -6.0f, -1.0f};
        g.room_hi = {6.0f, 6.0f, 11.0f};
        g.interior_light = &light;
        render::SetEffectsLocationGeometry(g);
    }
};

// The mean over a block of the picture's columns (the harness's middle rows) of what the window gives a pixel:
// `shown` of its form factor (the picture's value of that light).
float MeanFormFactor(
    const fx::InteriorLight::Window &w, float reach, uint32_t x0, uint32_t x1,
    const std::function<float(float)> &shown = [](float f) { return f; })
{
    double sum = 0.0;
    int n = 0;
    for (uint32_t y = kSize / 4; y < 3 * kSize / 4; ++y)
        for (uint32_t x = x0; x < x1; ++x, ++n)
        {
            const glm::vec3 p{-2.0f + 4.0f * (float(x) + 0.5f) / float(kSize),
                              2.0f - 4.0f * (float(y) + 0.5f) / float(kSize), 5.0f};
            sum += shown(fx::WindowFormFactor(w, reach, p, {0.0f, 0.0f, -1.0f}));
        }
    return float(sum / n);
}
} // namespace

TEST_CASE("an interior's window lights the wall by its share of the hemisphere, in the sky's colour")
{
    Harness &h = harness();
    h.Settle(2);
    const float sun = h.sun;
    const uint32_t ambient = h.ambient;
    h.sun = 0.0f;
    h.ambient = 0x000000;
    h.sky = {0.1f, 0.2f, 0.4f};
    const render::EffectsSurfaceMaterial plain{};
    const auto render_room = [&](const WindowRoom &room, std::array<uint32_t, 2> columns) {
        room.Set();
        h.columns = columns;
        for (int frame = 0; frame < 4; ++frame)
            h.Render(&plain);
        return h.Render(&plain);
    };
    const std::array<uint32_t, 2> left{kSize / 8, 3 * kSize / 8}, right{5 * kSize / 8, 7 * kSize / 8};
    const WindowRoom room(true, 6.0f);
    const Mean near = render_room(room, left), far = render_room(room, right);
    const WindowRoom away(false, 6.0f);
    const Mean outside = render_room(away, left);
    // The same window behind a wall, as the room's probes see it: open to the left block, hidden from the right one.
    WindowRoom walled(true, 6.0f);
    fx::InteriorLight::Grid &probes = walled.light.volumes[0].grid;
    probes.box = walled.light.volumes[0].box;
    probes.box.size.x = 4.0f;
    probes.dims = {4, 1, 1};
    for (auto &period : probes.periods)
        period.assign(4, fx::InteriorLight::Probe{{}, {}, true});
    probes.windows = 1;
    probes.sight = {255, 255, 0, 0};
    const Mean open = render_room(walled, left), hidden = render_room(walled, right);
    // A volume that tints the windows' light red.
    WindowRoom tinted(true, 6.0f);
    for (fx::InteriorLight::Settings &settings : tinted.light.volumes[0].periods)
        settings.window_tint = {1.0f, 0.0f, 0.0f};
    const Mean red = render_room(tinted, left);
    h.columns = {kSize / 4, 3 * kSize / 4};
    render::SetEffectsLocationGeometry({});
    h.sun = sun;
    h.ambient = ambient;
    h.sky = glm::vec3(0.0f);
    // The picture holds the light's square root (gamma 2): the blocks' light in the ratio of their form factors.
    const fx::InteriorLight::Window &w = room.light.windows[0];
    const float expected =
        std::sqrt(MeanFormFactor(w, 12.0f, left[0], left[1]) / MeanFormFactor(w, 12.0f, right[0], right[1]));
    INFO("near " << near.luma() << " far " << far.luma() << " expected ratio " << expected << " outside "
                 << outside.luma() << " near b/r " << near.b / std::max(near.r, 1.0f));
    CHECK(near.luma() > 20.0f);
    CHECK(near.luma() / std::max(far.luma(), 1.0f) == Approx(expected).epsilon(0.15));
    // The level: the albedo (sRGB 180: linear 0.456) times the window's blue (1) times its intensity and form factor,
    // through the picture's compression (fxCompressHdr) and square root.
    const float albedo = std::pow((180.0f / 255.0f + 0.055f) / 1.055f, 2.4f);
    const glm::vec3 colour = h.sky / 0.4f;
    const float luma = glm::dot(colour, glm::vec3(0.2126f, 0.7152f, 0.0722f));
    const float blue = MeanFormFactor(w, 12.0f, left[0], left[1], [&](float f) {
        const float c = albedo * 6.0f * f;
        return 255.0f * std::sqrt(c / (1.0f + 0.6666667f * luma * c));
    });
    INFO("near blue " << near.b << " expected " << blue);
    CHECK(near.b == Approx(blue).epsilon(0.1));
    // Its colour is the sky's at its brightest channel 1 (b 4x r in light: 2x in the picture).
    CHECK(near.b / std::max(near.r, 1.0f) == Approx(2.0f).epsilon(0.15));
    INFO("open " << open.luma() << " hidden " << hidden.luma() << " tinted " << red.r << "/" << red.b);
    CHECK(open.luma() > 0.85f * near.luma());
    CHECK(hidden.luma() < 0.4f * far.luma());
    // The tint is the light's hue: its brightest channel stays at the window's intensity.
    CHECK(red.r == Approx(near.b).epsilon(0.1));
    CHECK(red.b < 3.0f);
    // Facing away, it lights the other side, not the wall.
    CHECK(outside.luma() < 3.0f);
}

// A closed room a hundred metres from the world's origin, the quad on its back wall, by day: the sun shines on the wall
// from the camera's side and does not get in, whatever the preset, and the camera's exposure is the room's.
TEST_CASE("a closed room is as bright on every preset, and no sun gets into it")
{
    Harness &h = harness();
    const glm::vec3 at{100.0f, 0.0f, 0.0f};
    fx::InteriorLight light;
    fx::InteriorLight::Volume &volume = light.volumes.emplace_back();
    volume.box.center = at + glm::vec3(0.0f, 0.0f, 2.0f);
    volume.box.size = {8.0f, 8.0f, 8.0f};
    for (fx::InteriorLight::Settings &settings : volume.periods)
    {
        settings.diffuse = 1.0f;
        settings.exposure_ev = 1.0f;
    }
    std::vector<glm::vec3> positions;
    for (int corner = 0; corner < 8; ++corner)
        positions.push_back(at +
                            glm::vec3(corner & 1 ? 3.0f : -3.0f, corner & 2 ? 3.0f : -3.0f, corner & 4 ? 5.1f : -1.0f));
    const std::vector<uint32_t> indices{0, 1, 3, 0, 3, 2, 4, 5, 7, 4, 7, 6, 0, 1, 5, 0, 5, 4,
                                        2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 3, 7, 1, 7, 5};
    const std::vector<uint32_t> colors(8, 0xFF808080);
    const std::vector<std::array<float, 2>> uvs(8, {0.0f, 0.0f});
    const std::array<glm::vec3, 1> walk{at + glm::vec3(0.0f, -2.9f, 2.0f)};
    render::EffectsLocationGeometry room;
    room.name = "closed room";
    room.positions = positions;
    room.colors = colors;
    room.uvs = uvs;
    room.indices = indices;
    room.interior = true;
    room.room_lo = at + glm::vec3(-3.5f, -3.5f, -1.5f);
    room.room_hi = at + glm::vec3(3.5f, 3.5f, 5.5f);
    room.walk = walk;
    room.interior_light = &light;
    const float sun = h.sun;
    const render::EffectsSurfaceMaterial plain{};
    const auto settled = [&] {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        const auto &place = effects::Host::instance().place();
        do
        {
            h.Render(&plain);
            SDL_Delay(2);
        } while (place.state() == effects::PlaceBake::State::Building && std::chrono::steady_clock::now() < deadline);
        SDL_Delay(400); // the volume fades in
        h.Render(&plain);
        return h.Render(&plain);
    };
    std::array<Mean, 3> dark;
    for (const int preset : {0, 1, 2}) // the later ones over the same place
    {
        h.Settle(preset);
        render::SetEffectsWorldOrigin(at); // the camera steps into the room under this preset
        render::SetEffectsLocationGeometry(room);
        h.Render(&plain);                    // the frame that brings the place
        const Mean first = h.Render(&plain); // before its volume is whole
        const Mean lit = settled();
        h.sun = 0.0f;
        const Mean unlit = dark[size_t(preset)] = settled();
        h.sun = sun;
        INFO("preset " << preset << ": with the sun " << lit.luma() << ", at first " << first.luma() << ", without "
                       << unlit.luma());
        CHECK(unlit.luma() > 20.0f);
        CHECK(lit.luma() == Approx(unlit.luma()).margin(1.0f));
        if (preset == 0)
            CHECK(first.luma() < unlit.luma() + 2.0f);
        render::SetEffectsWorldOrigin({0.0f, 0.0f, 0.0f});
    }
    render::SetEffectsWorldOrigin(at);
    // Flooded, the room's light takes the water's colour, with no sun to give it a direction.
    h.sun = 0.0f;
    h.during = [](Device &) { render::SetEffectsSeaFrame(Shallows(3.0f)); };
    const Mean flooded = settled();
    h.during = nullptr;
    render::SetEffectsSeaFrame({});
    INFO("flooded " << flooded.r << " " << flooded.b);
    CHECK(flooded.b > 10.0f);
    CHECK(flooded.r < 0.75f * flooded.b);
    for (fx::InteriorLight::Settings &settings : volume.periods)
        settings.exposure_ev = 0.0f;
    render::SetEffectsLocationGeometry(room);
    const Mean plain_exposure = settled();
    h.sun = sun;
    render::SetEffectsLocationGeometry({});
    render::SetEffectsWorldOrigin({0.0f, 0.0f, 0.0f});
    // Without the volume's EV the light would be half: 1 / sqrt(2) of this in the picture.
    INFO("without the room's exposure " << plain_exposure.luma());
    CHECK(dark[2].luma() > 1.2f * plain_exposure.luma());
    INFO("low " << dark[0].luma() << " medium " << dark[1].luma() << " high " << dark[2].luma());
    CHECK(dark[0].luma() == Approx(dark[2].luma()).margin(3.0f));
    CHECK(dark[1].luma() == Approx(dark[2].luma()).margin(3.0f));
}

TEST_CASE("every lighting volume of an interior recolours its part, and the probes lie over their own box")
{
    Harness &h = harness();
    h.Settle(2);
    const uint32_t ambient = h.ambient;
    const float sun = h.sun;
    h.sun = 0.0f;
    h.ambient = 0x808080;
    // Two volumes side by side over the quad (x -2..0 and 0..2): the left one leaves the ambient red, the right one
    // blue. The right one's probes, all green, lie over a box 0.5 m off its own (the bake was made before the volume
    // moved), still over the right half.
    // A probe that sees everything around it.
    const auto seen = [](glm::vec3 dc) {
        fx::InteriorLight::Probe probe{dc, {}, true};
        probe.depth.fill(100.0f);
        return probe;
    };
    WindowRoom room(true, 0.0f);
    room.light.windows.clear();
    room.light.volumes.clear();
    const auto add = [&](float x, glm::vec3 tint) {
        fx::InteriorLight::Volume &v = room.light.volumes.emplace_back();
        v.box.center = {x, 0.0f, 5.0f};
        v.box.size = {2.0f, 12.0f, 12.0f};
        v.blend_distance = 0.01f;
        for (fx::InteriorLight::Settings &settings : v.periods)
        {
            settings.diffuse = settings.tint_mix = 1.0f;
            settings.tint = tint;
            settings.exposure_ev = 0.0f;
        }
    };
    add(-1.0f, {1.0f, 0.05f, 0.05f});
    add(1.0f, {0.05f, 0.05f, 1.0f});
    fx::InteriorLight::Grid &grid = room.light.volumes[1].grid;
    grid.box.center = {1.0f, 0.5f, 5.0f};
    grid.box.size = {2.0f, 12.0f, 12.0f};
    grid.dims = {1, 1, 1};
    for (auto &period : grid.periods)
        period = {seen({0.0f, 8.0f, 0.0f})};
    const render::EffectsSurfaceMaterial plain{};
    const auto render_room = [&](std::array<uint32_t, 2> columns) {
        room.Set();
        h.columns = columns;
        for (int frame = 0; frame < 4; ++frame)
            h.Render(&plain);
        return h.Render(&plain);
    };
    const Mean left = render_room({kSize / 8, 3 * kSize / 8}), right = render_room({5 * kSize / 8, 7 * kSize / 8});
    // Two probes along x over the box x 1..3, the one at x 1.5 dark, the one at 2.5 green: laid over the volume's box
    // (x 0..2) instead, the green one would stand over the block x 0.5..1.5.
    grid.box.center = {2.0f, 0.0f, 5.0f};
    grid.dims = {2, 1, 1};
    for (auto &period : grid.periods)
        period = {seen({0.0f, 0.0f, 0.0f}), seen({0.0f, 8.0f, 0.0f})};
    const Mean shifted = render_room({5 * kSize / 8, 7 * kSize / 8});
    const auto restore = [&] {
        h.columns = {kSize / 4, 3 * kSize / 4};
        render::SetEffectsLocationGeometry({});
        h.ambient = ambient;
        h.sun = sun;
    };
    INFO("left " << left.r << "/" << left.g << "/" << left.b << ", right " << right.r << "/" << right.g << "/"
                 << right.b);
    CHECK(left.r > 2.0f * left.b);
    CHECK(left.g < left.r);          // no probes on the left
    CHECK(right.b > 2.0f * right.r); // the second volume is drawn
    CHECK(right.g > 1.5f * right.b); // its probes, though their box is not the volume's
    INFO("shifted " << shifted.r << "/" << shifted.g << "/" << shifted.b);
    CHECK(shifted.g < 0.5f * right.g); // over their own box the green probe lies beyond the block
    // Probes of their own in the left volume too, red: each volume lights its half by its own.
    fx::InteriorLight::Grid &other = room.light.volumes[0].grid;
    other.box = room.light.volumes[0].box;
    other.dims = {1, 3, 1};
    for (auto &period : other.periods)
        period = {seen({8.0f, 0.0f, 0.0f}), seen({8.0f, 0.0f, 0.0f}), seen({8.0f, 0.0f, 0.0f})};
    grid.box = room.light.volumes[1].box;
    grid.dims = {1, 1, 1};
    for (auto &period : grid.periods)
        period = {seen({0.0f, 8.0f, 0.0f})};
    const Mean red = render_room({kSize / 8, 3 * kSize / 8}), green = render_room({5 * kSize / 8, 7 * kSize / 8});
    restore();
    INFO("red " << red.r << "/" << red.g << ", green " << green.r << "/" << green.g);
    CHECK(red.r > 2.0f * red.g);
    CHECK(green.g > 1.5f * green.r);
}

TEST_CASE("an interior's probes light a surface only from in front of it and where they see it")
{
    // The quad (z 5, facing the camera: -z) in a box of 2 x 1 x 2 probes, x -1.5 / 1.5, z 4 (in front) / 6 (behind):
    // in front on the left a bright probe whose every bin meets a surface 5 cm away (it sees nothing of the quad), on
    // the right a dim one that sees it, behind both bright ones. The room has no ambient and no windows.
    WindowRoom room(true, 0.0f);
    room.light.windows.clear();
    room.light.volumes[0].box.center = {0.0f, 0.0f, 5.0f};
    room.light.volumes[0].box.size = {6.0f, 4.0f, 4.0f};
    room.light.volumes[0].blend_distance = 0.1f;
    fx::InteriorLight::Grid &grid = room.light.volumes[0].grid;
    grid.box = room.light.volumes[0].box;
    grid.dims = {2, 1, 2};
    fx::InteriorLight::Probe blind{{1.0f, 1.0f, 1.0f}, {}, true}, dim{{0.2f, 0.2f, 0.2f}, {}, true},
        behind{{1.0f, 1.0f, 1.0f}, {}, true};
    blind.depth.fill(0.05f);
    dim.depth.fill(100.0f);
    behind.depth.fill(100.0f);
    for (auto &period : grid.periods)
        period = {blind, dim, behind, behind};
    Harness &h = harness();
    h.Settle(2);
    const float sun = h.sun;
    const uint32_t ambient = h.ambient;
    h.sun = 0.0f;
    h.ambient = 0x000000;
    const render::EffectsSurfaceMaterial plain{};
    room.Set();
    const auto render_block = [&](std::array<uint32_t, 2> columns) {
        h.columns = columns;
        for (int frame = 0; frame < 4; ++frame)
            h.Render(&plain);
        return h.Render(&plain);
    };
    const Mean left = render_block({kSize / 8, 3 * kSize / 8}), right = render_block({5 * kSize / 8, 7 * kSize / 8});
    h.columns = {kSize / 4, 3 * kSize / 4};
    render::SetEffectsLocationGeometry({});
    h.sun = sun;
    h.ambient = ambient;
    // On the right the dim probe alone (the bright ones behind the quad take no part): the albedo (sRGB 180) times
    // its light, through the picture's compression and square root.
    const float albedo = std::pow((180.0f / 255.0f + 0.055f) / 1.055f, 2.4f);
    const float c = albedo * 0.2f;
    const float expected = 255.0f * std::sqrt(c / (1.0f + 0.6666667f * c));
    INFO("left " << left.luma() << " right " << right.luma() << " expected " << expected);
    CHECK(right.luma() == Approx(expected).epsilon(0.1));
    // On the left the bright probe is blind: only the dim one's thin share there, faded.
    CHECK(left.luma() < right.luma());
}

TEST_CASE("running water: its strip's opacity, own colour and foam")
{
    Harness &h = harness();
    h.to_sun = {0.0f, 1.0f, -1.0f};
    h.normal = {0.0f, 0.95f, -0.31f}; // nearly level
    h.clear = 0xFFFF0000;
    h.blended = true;
    h.Settle(2);
    const render::EffectsSurfaceMaterial water{.river = true};
    const auto strip = [&](uint32_t color, float number, float speed) {
        h.color = color;
        h.uv1 = {number, speed};
        return h.Render(&water);
    };
    // A river (4101) with no foam: the red behind it shows as far as the vertices' blue leaves it.
    const Mean clear = strip(0xFF004000, -4101.0f, 0.35f), opaque = strip(0xFF0040FF, -4101.0f, 0.35f);
    // Under the foot of a fall (3/8 further down) it foams.
    const Mean calm = strip(0xFFFF40FF, -4101.0f, 0.35f), churned = strip(0xFFFF40FF, -4101.375f, 0.35f);
    // A colour of its own (0xFF2020) with the kind and the speed 0.5 in the number.
    const Mean tinted = strip(0xFF0040FF, -(8192.0f + 1.0f + 4.0f * 10500.0f), float(0xFF2020));
    // A plain strip, its vertices without numbers and white: the same water as a strip painted as it is.
    const Mean painted = strip(0xFF4099D9, -4101.0f, 0.35f);
    h.color = 0xFFFFFFFF;
    h.uv1.reset();
    const render::EffectsSurfaceMaterial plain_water{.river = true, .river_flow = 0.35f};
    const Mean plain = h.Render(&plain_water);
    h.normal = {0.0f, 0.0f, -1.0f};
    h.clear = 0xFF000000;
    h.blended = false;
    INFO("plain r " << plain.r << " g " << plain.g << ", painted r " << painted.r << " g " << painted.g);
    INFO("clear r " << clear.r << ", opaque r " << opaque.r << " g " << opaque.g << ", calm " << calm.luma()
                    << ", churned " << churned.luma() << ", tinted r " << tinted.r << " g " << tinted.g);
    CHECK(clear.r > opaque.r + 60.0f);
    CHECK(churned.luma() > calm.luma() + 30.0f);
    CHECK(tinted.r > opaque.r + 20.0f);
    CHECK(tinted.r > tinted.g + 20.0f);
    CHECK(plain.r == Approx(painted.r).margin(2.0));
    CHECK(plain.g == Approx(painted.g).margin(2.0));
}

TEST_CASE("an object that blends into the ground takes the ground's colour at its foot and keeps its own above")
{
    Harness &h = harness();
    h.to_sun = {0.0f, 1.0f, -1.0f};
    h.Settle(2);
    // The ground: a green plane at y = -1 under the quad, seen edge-on by the camera; the ground's clip sees it from
    // above. Drawn as a town's ground is: not the place's still geometry (it has no collision of its own), and darkened
    // by its stage 1 as Basse-Terre's (sRGB 90: linear 0.102 x 5 = 0.51).
    shim::Texture2D *green = h.Texture(0xFF20C020);
    shim::Texture2D *shade = h.Texture(0xFF5A5A5A);
    render::EffectsSurfaceMaterial ground{.occlusion_uv1 = true, .terrain_source = true};
    Painted painted({Slot("red", kRed & kMiddle)}, 0, 1, Slot("blue", kBlue & kMiddle),
                    SolidLayer("mask_white", 0xFFFFFFFF));
    painted.material.terrain_source = true;
    // Their numbers without the noise at full strength, and the ground's colour as it is (no luminance of the object
    // kept).
    render::EffectsSurfaceMaterial object{.terrain_blending = render::EffectsTerrainBlending{
                                              .strength = 1.0f, .noise = 0.0f, .preserve_luminance = 0.0f}};
    h.during = [&](Device &device) {
        std::vector<Vertex> plane;
        const float corners[6][2] = {{0, 0}, {1, 0}, {0, 1}, {0, 1}, {1, 0}, {1, 1}};
        for (const auto &c : corners)
            plane.push_back({{-4.0f + 8.0f * c[0], -1.0f, 1.0f + 8.0f * c[1]},
                             {0.0f, 1.0f, 0.0f},
                             0xFFFFFFFF,
                             {c[0], c[1]},
                             {c[0], c[1]}});
        device.SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2);
        device.SetTexture(0, green);
        device.SetTexture(1, shade);
        render::SetEffectsSurfaceMaterial(&ground);
        check(device.DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, plane.data(), sizeof(Vertex)), "ground");
        device.SetTexture(1, nullptr);
        // On its right, x from 1.2, a painted ground: a red slot, from x 1.6 on under a blue road.
        std::vector<render::PaintedVertex> right;
        for (const auto &[from, to, roads] : {std::tuple{1.2f, 1.6f, 0}, std::tuple{1.6f, 4.0f, 1}})
            for (const auto &c : corners)
            {
                render::PaintedVertex &v = right.emplace_back();
                v.position = {from + (to - from) * c[0], -0.999f, 1.0f + 8.0f * c[1]};
                v.normal = {0.0f, 1.0f, 0.0f};
                v.weights = {255, 0, 0};
                v.roads = uint8_t(roads);
                v.road = {c[0], c[1]};
            }
        device.SetFVF(kPaintedFvf);
        render::SetEffectsSurfaceMaterial(&painted.material);
        check(device.DrawPrimitiveUP(D3DPT_TRIANGLELIST, 4, right.data(), sizeof(right[0])), "painted ground");
        render::SetEffectsSurfaceMaterial(nullptr);
    };
    for (int frame = 0; frame < 3; ++frame) // asked for, baked, read
        h.RenderLayered(object);
    h.rows = {46, 48};
    h.columns = {53, 56};
    const Mean on_slot = h.Render(&object);
    h.columns = {59, 63};
    const Mean on_road = h.Render(&object);
    h.columns = {kSize / 4, 3 * kSize / 4};
    h.rows = {46, 48}; // y -1..-0.9: the foot, within 0.1 m of the ground
    const Mean foot = h.Render(&object);
    h.rows = {16, 32}; // y 0..1: 1 m and more above it, beyond the 0.45 m edge
    const Mean above = h.Render(&object);
    h.during = nullptr;
    h.rows = {kSize / 4, 3 * kSize / 4};
    render::EffectsSurfaceMaterial plain{};
    h.rows = {46, 48};
    const Mean own = h.Render(&plain);
    // The ground as it is drawn, on the object's own face: its colour times its stage 1.
    shim::Texture2D *const albedo = h.albedo;
    h.albedo = green;
    h.second = shade;
    const render::EffectsSurfaceMaterial staged{.occlusion_uv1 = true};
    const Mean drawn = h.Render(&staged);
    h.albedo = albedo;
    h.second = nullptr;
    h.rows = {kSize / 4, 3 * kSize / 4};
    const effects::TerrainClip &clip = effects::Host::instance().lighting().terrain_clip();
    INFO("the clip: " << (clip.bound() ? "baked" : "none") << ", its last bake took " << clip.baked_draws()
                      << " ground draws");
    INFO("foot " << foot.r << " " << foot.g << " " << foot.b << ", above " << above.r << " " << above.g << " "
                 << above.b << ", the object alone at its foot " << own.r << " " << own.g << " " << own.b
                 << ", the ground as drawn there " << drawn.r << " " << drawn.g << " " << drawn.b);
    INFO("on the painted slot " << on_slot.r << " " << on_slot.g << " " << on_slot.b << ", on its road " << on_road.r
                                << " " << on_road.g << " " << on_road.b);
    CHECK(Dominant(on_slot, &Mean::r));
    CHECK(Dominant(on_road, &Mean::b));
    // At the foot: mostly the ground's green (0.9..1 of it: the edge); above: the object's grey.
    CHECK(foot.g > foot.r + 40.0f);
    // And no brighter than the ground beside it: its colour as drawn, stage 1 and all (the object's own 0..0.1 of
    // grey adds at most 2 %).
    CHECK(foot.g <= drawn.g * 1.05f);
    CHECK(std::fabs(own.g - own.r) < 6.0f);
    CHECK(std::fabs(above.g - above.r) < 6.0f);
}
