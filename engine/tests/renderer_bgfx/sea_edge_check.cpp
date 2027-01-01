// The sea's soft edges (fs_port_sea2.sc with fx::SeaDepth, «Высокая») at the edges of objects in front of the sea,
// through the shim on OpenGL ES in an SDL window (an X display, like skinning_check).
//
// The game's Sea2 port draws a calm sea below the camera; an opaque post stands in front of it and ends above the
// water, so no water lies in front of anything: the soft edges have nothing to fade. «Высокая» with soft edges must
// then draw exactly the picture «Высокая» draws without them. The capture once held the post's distance for the
// water pixels next to it (a coarser capture; a multisampled edge pixel) and faded them out: bright fringes along
// every rope, sail and hull over the sea on the phone.
//
// The same sea displaced on the GPU (sea_surface.sh: a flat grid lifted to the same height by the wave field at
// D3DVERTEXTEXTURESAMPLER0) must draw the CPU's picture with the soft edges on: their scene depth capture is a draw
// of its own right before the first sea draw, and a vertex texture bound before it went with it (a flat sea on
// Vulkan, where nothing stays bound between draws).
//
// On Vulkan, the sea's own passes (patches/bgfx-vulkan-traffic-counters.patch): the backdrop (the post drawn again,
// depth only) and the capture each write every pixel of their target, so neither loads what was there before.
// Under the loading cover (a scene under preparation, its cover presented, something new needed) the game picture is
// drawn hidden and the sea's draws discarded: after the first such frame neither pass runs; the first frame after the
// cover draws them again and the same picture as before it.
// Clear water (a game's settings that state the light inside the water apart from its colours) over a sandy bed a metre
// and a half down shows the bed and still reads as water: every near pixel differs from the bare bed, with the shallows
// a place may have and without them.
// What lies behind the water, drawn on its own ahead of the scene (effects/sea_underlay.hpp: the sea's frame has a lid)
// is what a copy of the scene gives (no lid): the same picture, over a bed and with a pile that stands in the water,
// and on Vulkan the scene is one render pass where the copy cuts it in two. The whole run again as on a device without
// D24S8 render targets (no_d24s8.hpp): the backdrop's depth is a copy of the scene's in its format.
#include "device.hpp"
#include "ports.hpp"
#include "effects/scene_reveal.hpp"
#include "check_backend.hpp"
#include "gpu_passes.hpp"
#include "no_d24s8.hpp"
#include "../../shaders/include/port_registers.sh"
#include "sea_surface_gpu.hpp"

#include <SDL2/SDL.h>
#include <bgfx/storm_vk_traffic.h>
#include <glm/gtc/packing.hpp>
#include "storm/render/effects.hpp"
#include "storm/render/perf_stats.hpp"
#include "storm/render/pipelines.hpp"

#include <algorithm>
#include <array>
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

constexpr uint32_t kWidth = 160, kHeight = 96;
constexpr int kMaxSwitchFrames = 200;

void check(HRESULT result, const char *what)
{
    if (FAILED(result))
    {
        std::fprintf(stderr, "FAIL: %s returned 0x%08x\n", what, static_cast<unsigned>(result));
        std::exit(1);
    }
}

struct SeaVertex
{
    float x, y, z;
    float nx, ny, nz;
    float u, v;
};

struct PostVertex
{
    float x, y, z;
    uint32_t color;
};

using Picture = std::vector<uint8_t>;

// The reference blob CTechnique hands the device for a ported technique shader (ports.hpp).
std::vector<DWORD> shader_ref(const std::string &key)
{
    std::vector<DWORD> words{shim::kShaderRefMagic};
    std::string padded = key;
    padded.resize((key.size() / 4 + 1) * 4, '\0');
    for (size_t i = 0; i < padded.size(); i += 4)
    {
        DWORD word = 0;
        std::memcpy(&word, padded.data() + i, 4);
        words.push_back(word);
    }
    words.push_back(0x0000FFFF);
    return words;
}

// What lies under the sea and how the water shows it.
struct Water
{
    bool bed = false;      // sand 1.5 m under the still water
    bool drawn = true;     // the sea itself
    bool shallows = false; // the place's own clearness (fs_port_sea2.sc seaShallows)
    bool pile = false;     // the post goes down into the bed
    bool lid = false;      // the sea's frame has a lid just over the still water
};

class Scene
{
  public:
    Water water;

    explicit Scene(Device &device) : d_(device)
    {
        check(d_.CreateOffscreenPlainSurface(kWidth, kHeight, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &readback_, nullptr),
              "CreateOffscreenPlainSurface");
        check(d_.GetRenderTarget(0, &back_), "GetRenderTarget");
        const std::vector<DWORD> vs = shader_ref("sea_sea2_vertex_shader"), ps = shader_ref("sea_sea2_pixel_shader");
        check(d_.CreateVertexShader(vs.data(), &vs_), "CreateVertexShader(sea2)");
        check(d_.CreatePixelShader(ps.data(), &ps_), "CreatePixelShader(sea2)");
        // The wave field (sea_surface_gpu.hpp: one cascade of 4 x 4 samples, RGBA16F dx, h, dz): every sample 3 m
        // below the still level, no displacement across.
        constexpr uint32_t kField = 4;
        check(d_.CreateTexture(kField, kField, 1, 0, D3DFMT_A16B16G16R16F, D3DPOOL_MANAGED, &field_, nullptr),
              "CreateTexture(field)");
        D3DLOCKED_RECT field;
        check(field_->LockRect(0, &field, nullptr, 0), "LockRect(field)");
        for (uint32_t y = 0; y < kField; ++y)
            for (uint32_t x = 0; x < kField; ++x)
                reinterpret_cast<uint64_t *>(static_cast<uint8_t *>(field.pBits) + y * field.Pitch)[x] =
                    glm::packHalf4x16(glm::vec4(0.0f, -3.0f, 0.0f, 0.0f));
        field_->UnlockRect(0);
        // No shore (sea_surface_gpu.hpp: its registers 0, one texel of zeros).
        check(d_.CreateTexture(1, 1, 1, 0, D3DFMT_A32B32G32R32F, D3DPOOL_MANAGED, &shore_, nullptr),
              "CreateTexture(shore)");
        D3DLOCKED_RECT shore;
        check(shore_->LockRect(0, &shore, nullptr, 0), "LockRect(shore)");
        std::memset(shore.pBits, 0, 16);
        shore_->UnlockRect(0);
        // The reflected scene: one sky colour.
        check(d_.CreateCubeTexture(4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &env_, nullptr), "CreateCubeTexture");
        for (int face = 0; face < 6; ++face)
        {
            D3DLOCKED_RECT rect;
            check(env_->LockRect(static_cast<D3DCUBEMAP_FACES>(face), 0, &rect, nullptr, 0), "LockRect(cube)");
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 4; ++x)
                    *reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(rect.pBits) + y * rect.Pitch + x * 4) =
                        0xFF6080A0;
            env_->UnlockRect(static_cast<D3DCUBEMAP_FACES>(face), 0);
        }
    }
    ~Scene()
    {
        readback_->Release();
        back_->Release();
        vs_->Release();
        ps_->Release();
        field_->Release();
        shore_->Release();
        env_->Release();
    }

    // `gpu_surface`: the sea a flat grid at y = 0 that the vertex shader lifts from the field (c4..c8, c8.w = 1),
    // otherwise the vertices as the CPU writes them (c8.w = 0). `read_back`: the picture is returned (a read-back
    // submits a frame of its own).
    Picture render(bool gpu_surface = false, bool read_back = true)
    {
        const render::PerfCounters start = render::PerfTotals();
        check(d_.BeginScene(), "BeginScene");
        check(d_.SetRenderTarget(0, back_), "SetRenderTarget");
        // Magenta under the sea: what a faded water pixel would show.
        check(d_.Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFFFF00FF, 1.0f, 0), "Clear");
        D3DMATRIX identity{};
        identity.m[0][0] = identity.m[1][1] = identity.m[2][2] = identity.m[3][3] = 1.0f;
        render::EffectsSeaFrame sea_frame;
        sea_frame.look = glm::vec3(0.0f, 0.0f, 1.0f);
        if (water.lid)
            sea_frame.lid = glm::vec4(0.0f, -1.0f, 0.0f, -2.9f);
        // D3D left-handed perspective, 90 degrees vertically, near 0.5, far 500.
        D3DMATRIX projection{};
        const float n = 0.5f, f = 500.0f;
        projection.m[0][0] = static_cast<float>(kHeight) / kWidth;
        projection.m[1][1] = 1.0f;
        projection.m[2][2] = f / (f - n);
        projection.m[2][3] = 1.0f;
        projection.m[3][2] = -n * f / (f - n);
        d_.SetTransform(D3DTS_WORLD, &identity);
        d_.SetTransform(D3DTS_VIEW, &identity);
        d_.SetTransform(D3DTS_PROJECTION, &projection);
        render::SetEffectsCameraView(glm::mat4(1.0f), glm::vec3(0.0f));
        render::SetEffectsSeaFrame(sea_frame);
        d_.SetRenderState(D3DRS_ZENABLE, TRUE);
        d_.SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
        d_.SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        d_.SetRenderState(D3DRS_LIGHTING, FALSE);
        d_.SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        d_.SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2);
        d_.SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        d_.SetTexture(0, nullptr);
        // A post 6 m ahead, 0.6 m wide, from 0.5 m above the water up out of the picture: thin dark edges over the sea.
        const uint32_t grey = 0xFF404040;
        const float foot = water.pile ? -4.5f : -2.5f;
        const PostVertex post[6] = {{-0.3f, foot, 6}, {0.3f, foot, 6}, {-0.3f, 20, 6},
                                    {-0.3f, 20, 6},   {0.3f, foot, 6}, {0.3f, 20, 6}};
        PostVertex coloured[6];
        for (int i = 0; i < 6; ++i)
            coloured[i] = {post[i].x, post[i].y, post[i].z, grey};
        d_.SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE);
        check(d_.DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, coloured, sizeof(PostVertex)), "draw (post)");

        if (water.bed)
        {
            const uint32_t sand = 0xFFC8B48C;
            const PostVertex bed[6] = {{-400, -4.5f, 1, sand},   {400, -4.5f, 1, sand}, {-400, -4.5f, 450, sand},
                                       {-400, -4.5f, 450, sand}, {400, -4.5f, 1, sand}, {400, -4.5f, 450, sand}};
            check(d_.DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, bed, sizeof(PostVertex)), "draw (bed)");
        }

        // The sea: the Sea2 technique (src/techniques/weather/sea.fx) with the constants SEA::Realize sets.
        d_.SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        d_.SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
        d_.SetRenderState(D3DRS_DESTBLEND, D3DBLEND_SRCALPHA);
        d_.SetVertexShader(vs_);
        d_.SetPixelShader(ps_);
        d_.SetTexture(3, env_);
        d_.SetTexture(D3DVERTEXTEXTURESAMPLER0, field_);
        d_.SetTexture(D3DVERTEXTEXTURESAMPLER1, shore_);
        float c[PORT_VSC_SEA][4] = {};
        const auto set = [&](int r, float x, float y, float z, float w) {
            c[r][0] = x, c[r][1] = y, c[r][2] = z, c[r][3] = w;
        };
        set(0, 0.0f, 3.0f, 0.0f, 0.0f); // no fog, no foam
        set(sea_gpu::kSeaCameraRegister, 0.0f, 0.0f, 0.0f, 1.0f);
        if (gpu_surface)
        {
            // One cascade 3 m below the still level at 0: 3 m below the camera; the other two absent.
            set(4, 1.0f, 0.0f, 0.0f, 0.0f);
            set(5, 0.0f, 0.0f, 0.0f, -1.0f);
            set(6, 0.0f, 0.0f, 0.0f, -1.0f);
            set(7, 0.0f, 0.0f, 0.0f, 0.0f);
            set(8, 0.0f, 0.0f, 1.0e12f, 1.0f);
        }
        // World-view-projection as the vertex shader reads it (the columns of the D3D matrix).
        for (int r = 0; r < 4; ++r)
            set(sea_gpu::kSeaWvpRegister + r, projection.m[0][r], projection.m[1][r], projection.m[2][r],
                projection.m[3][r]);
        d_.SetVertexShaderConstantF(0, &c[0][0], PORT_VSC_SEA);
        // No slope textures (flat), no whitecaps; the water look blue and opaque, nothing reflected.
        float p[30][4] = {};
        for (int r = 1; r <= 3; ++r)
            p[r][3] = -1.0f;
        p[8][0] = 0.04f, p[8][1] = 0.22f, p[8][2] = 0.39f, p[8][3] = 1.0f;
        p[14][0] = p[14][1] = p[14][2] = p[14][3] = 1.0f;
        if (water.bed)
        {
            // Clear: opaque over 5 m, a fifth absorbed a metre.
            p[26][3] = 1.0f;
            p[14][0] = 0.95f, p[14][1] = 0.0f, p[14][2] = 5.0f;
            p[15][2] = 0.2f, p[15][3] = 1.0f;
            p[16][0] = 0.05f, p[16][1] = 0.3f, p[16][2] = 0.3f;
            if (water.shallows)
            {
                p[27][0] = 0.6f, p[27][1] = p[27][2] = 0.17f, p[27][3] = 25.0f;
                p[28][0] = 0.06f, p[28][1] = 0.4f, p[28][2] = 0.4f, p[28][3] = 8.0f;
            }
        }
        d_.SetPixelShaderConstantF(0, &p[0][0], 30);
        // A calm sea 3 m below the camera, from 1 m ahead to the far plane.
        const float y = gpu_surface ? 0.0f : -3.0f;
        const SeaVertex sea[6] = {{-400, y, 1, 0, 1, 0, 0, 0},   {400, y, 1, 0, 1, 0, 1, 0},
                                  {-400, y, 450, 0, 1, 0, 0, 1}, {-400, y, 450, 0, 1, 0, 0, 1},
                                  {400, y, 1, 0, 1, 0, 1, 0},    {400, y, 450, 0, 1, 0, 1, 1}};
        d_.SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
        if (water.drawn)
            check(d_.DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, sea, sizeof(SeaVertex)), "draw (sea)");
        d_.SetVertexShader(nullptr);
        d_.SetPixelShader(nullptr);
        d_.SetTexture(3, nullptr);
        d_.SetTexture(D3DVERTEXTEXTURESAMPLER0, nullptr);
        d_.SetTexture(D3DVERTEXTEXTURESAMPLER1, nullptr);
        render::EffectsSceneComplete();
        check(d_.EndScene(), "EndScene");
        scene_work_ = render::PerfTotals().Since(start);
        if (!read_back)
        {
            check(d_.Present(), "Present");
            return {};
        }
        check(d_.GetRenderTargetData(back_, readback_), "GetRenderTargetData");
        D3DLOCKED_RECT locked;
        check(readback_->LockRect(&locked, nullptr, D3DLOCK_READONLY), "LockRect(readback)");
        Picture pixels(kWidth * kHeight * 4);
        for (uint32_t row = 0; row < kHeight; ++row)
            std::memcpy(&pixels[row * kWidth * 4], static_cast<uint8_t *>(locked.pBits) + row * locked.Pitch,
                        kWidth * 4);
        readback_->UnlockRect();
        check(d_.Present(), "Present");
        return pixels;
    }

    // The draws and views of the last frame's scene, without its read-back and Present: a Present also takes the
    // periodic copy of the shown frame (Device::copy_frame) when it is due by wall time, in whichever frame that is.
    const render::PerfCounters &scene_work() const
    {
        return scene_work_;
    }

  private:
    Device &d_;
    render::PerfCounters scene_work_;
    shim::Surface *readback_ = nullptr, *back_ = nullptr;
    shim::VertexShader *vs_ = nullptr;
    shim::PixelShader *ps_ = nullptr;
    shim::Texture2D *field_ = nullptr;
    shim::Texture2D *shore_ = nullptr;
    shim::CubeTexture *env_ = nullptr;
};

bool expect(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    return ok;
}

// Settles a settings change, then renders a few frames (the programs and the self-test come first).
Picture settled(Scene &scene, const std::vector<render::EffectsOption> &options, bool gpu_surface = false)
{
    render::ConfigureEffects(2, options);
    for (int i = 0; i < kMaxSwitchFrames && render::CurrentEffects().pending; ++i)
        scene.render(gpu_surface);
    Picture picture;
    for (int i = 0; i < 3; ++i)
        picture = scene.render(gpu_surface);
    return picture;
}

// Pixels whose colour differs by more than 2, and the largest difference.
uint32_t differing_pixels(const Picture &a, const Picture &b, uint32_t &worst)
{
    uint32_t differing = 0;
    worst = 0;
    for (size_t i = 0; i < a.size(); i += 4)
    {
        uint32_t d = 0;
        for (int ch = 0; ch < 3; ++ch)
            d = std::max<uint32_t>(d, std::abs(int(a[i + ch]) - int(b[i + ch])));
        worst = std::max(worst, d);
        differing += d > 2;
    }
    return differing;
}

// The render passes of the next frame whose traffic is published (frames without a read-back). `frame` renders one.
template <typename Frame> std::vector<bgfx::VkPassTraffic> traffic(Frame frame)
{
    std::vector<bgfx::VkPassTraffic> passes(256);
    const uint32_t after = shim::Context::instance().last_frame();
    for (;;)
    {
        frame();
        uint32_t frame = 0;
        const uint32_t count = bgfx::getVkPassTraffic(passes.data(), static_cast<uint32_t>(passes.size()), &frame);
        if (frame > after && count <= passes.size())
        {
            passes.resize(count);
            return passes;
        }
    }
}

bool has_pass(const std::vector<bgfx::VkPassTraffic> &passes, const char *name)
{
    return std::any_of(passes.begin(), passes.end(),
                       [&](const bgfx::VkPassTraffic &p) { return std::strcmp(p.name, name) == 0; });
}

bool sea_pass_traffic(Scene &scene)
{
    bool ok = true;
    const std::vector<bgfx::VkPassTraffic> passes = traffic([&] { scene.render(false, false); });
    for (const char *name : {"fx sea backdrop", "fx sea depth"})
    {
        const auto pass = std::find_if(passes.begin(), passes.end(),
                                       [&](const bgfx::VkPassTraffic &p) { return std::strcmp(p.name, name) == 0; });
        ok &= expect(pass != passes.end(), name);
        if (pass == passes.end())
            continue;
        // RGBA8 colour, D24S8 depth: 4 bytes a pixel; D32FS8 depth: 5.
        const bool depth = std::strcmp(name, "fx sea backdrop") == 0;
        const uint64_t bytes = uint64_t(pass->width) * pass->height * (depth && host_check::NoD24S8Asked() ? 5 : 4);
        std::printf("     [%s] %ux%u loaded %llu/%llu stored %llu/%llu\n", name, pass->width, pass->height,
                    static_cast<unsigned long long>(pass->loaded[0]), static_cast<unsigned long long>(pass->loaded[1]),
                    static_cast<unsigned long long>(pass->stored[0]), static_cast<unsigned long long>(pass->stored[1]));
        ok &= expect(pass->loaded[0] == 0 && pass->loaded[1] == 0, "  it loads nothing");
        ok &= expect(pass->stored[depth ? 1 : 0] == bytes && pass->stored[depth ? 0 : 1] == 0,
                     "  it stores its target once, for the next reader");
    }
    return ok;
}

// `reference`: the picture of the GPU surface with soft edges, drawn without a cover.
bool covered_frames(Scene &scene, const Picture &reference)
{
    bool ok = true;
    // The views of a scene without a cover: the game's, the backdrop's and the capture's.
    scene.render(true);
    const uint64_t views = scene.scene_work().views;
    effects::BeginSceneResources("location/sea_edge_check", 1);
    // A frame under the presented cover that needs something new: the next one is drawn hidden.
    const auto covered = [&] {
        render::ArmSceneCover(true);
        effects::SceneCoverDrawSubmitted(true, true);
        scene.render(true, false);
        effects::CurrentSceneReveal().demand();
    };
    covered(); // presents the cover
    covered(); // the first hidden frame still draws the sea's passes
    if (bgfx::getRendererType() == bgfx::RendererType::Vulkan)
    {
        const std::vector<bgfx::VkPassTraffic> passes = traffic(covered);
        ok &= expect(!has_pass(passes, "fx sea backdrop") && !has_pass(passes, "fx sea depth"),
                     "under the loading cover the sea's backdrop and depth capture are left out");
    }
    // A load's cover lasts seconds: two at 60 frames a second.
    for (int i = 0; i < 120; ++i)
        covered();
    // The cover is presented once more but nothing new is needed: the frames after it are drawn. The first one drawn
    // (its draws counted, not discarded) has the sea's passes and shows the sea as before the cover.
    render::ArmSceneCover(true);
    effects::SceneCoverDrawSubmitted(true, true);
    scene.render(true, false);
    Picture after;
    uint64_t after_views = 0;
    for (int i = 0; i < kMaxSwitchFrames && after.empty(); ++i)
    {
        Picture picture = scene.render(true);
        if (scene.scene_work().draws > 0)
            after = std::move(picture), after_views = scene.scene_work().views;
    }
    std::printf("     views of a scene: %llu without a cover, %llu in the first frame after it\n",
                static_cast<unsigned long long>(views), static_cast<unsigned long long>(after_views));
    ok &= expect(!after.empty() && after_views == views, "the first frame after the cover draws the sea's passes");
    uint32_t worst = 0;
    const uint32_t differing = after.empty() ? UINT32_MAX : differing_pixels(after, reference, worst);
    std::printf("     the first frame after the cover / without a cover: %u pixels differ by more than 2 (worst %u)\n",
                differing, worst);
    ok &= expect(differing == 0, "the first frame after the cover draws the sea as before it");
    return ok;
}

// The picture's lower quarter (the bed some metres ahead, 1.5 m of water over it), with and without the water.
bool shows_over_bed(Scene &scene)
{
    bool ok = true;
    for (const int soft : {1, 0})
    {
        scene.water = {.bed = true, .drawn = false};
        const Picture bare = settled(scene, {{"fx_sea_soft_edges", soft}});
        for (const bool shallows : {false, true})
        {
            scene.water = {.bed = true, .shallows = shallows};
            const Picture wet = settled(scene, {{"fx_sea_soft_edges", soft}});
            int least = 255;
            float red = 0.0f, blue = 0.0f;
            uint32_t n = 0;
            for (size_t i = size_t(kWidth) * (kHeight * 3 / 4) * 4; i < wet.size(); i += 4, ++n)
            {
                int d = 0;
                for (int ch = 0; ch < 3; ++ch)
                    d = std::max(d, std::abs(int(wet[i + ch]) - int(bare[i + ch])));
                least = std::min(least, d);
                blue += wet[i];
                red += wet[i + 2];
            }
            std::printf(
                "     water over a bed (soft edges %d, shallows %d): differs by at least %d, red %.0f blue %.0f\n",
                soft, shallows, least, red / n, blue / n);
            ok &= expect(least > 16, "a shallow bed under water is told from the bare bed in every pixel");
            ok &= expect(red < blue, "the water takes the sand's red first");
        }
    }
    scene.water = {};
    return ok;
}

bool behind_the_water(Scene &scene)
{
    bool ok = true;
    for (const bool pile : {false, true})
    {
        std::array<Picture, 2> pictures;
        for (const bool lid : {false, true})
        {
            scene.water = {.bed = true, .pile = pile, .lid = lid};
            pictures[lid] = settled(scene, {{"fx_sea_scene_colour", 1}});
            const uint64_t drawn = scene.scene_work().underlay_draws;
            std::printf("     %s, %s: %llu draws behind the water\n", pile ? "a pile in the water" : "a bed",
                        lid ? "a lid" : "no lid", static_cast<unsigned long long>(drawn));
            // The bed, and the pile when it reaches the water; nothing that stands over it.
            ok &= expect(drawn == (lid ? 1u + pile : 0u), "the draws that reach under the lid go behind the water");
            if (bgfx::getRendererType() == bgfx::RendererType::Vulkan)
            {
                const std::vector<bgfx::VkPassTraffic> passes = traffic([&] { scene.render(false, false); });
                const auto place = [&](const char *name) {
                    return std::find_if(passes.begin(), passes.end(), [&](const bgfx::VkPassTraffic &pass) {
                        return std::strcmp(pass.name, name) == 0;
                    });
                };
                // The underlay leaves out what the backdrop hides: this frame's, not the last one's.
                if (lid)
                    ok &= expect(place("fx sea backdrop") < place("fx sea underlay"), "  after this frame's backdrop");
                const auto scene_passes =
                    std::count_if(passes.begin(), passes.end(),
                                  [](const bgfx::VkPassTraffic &pass) { return shim::PassTraffic::IsScene(pass); });
                ok &= expect(has_pass(passes, lid ? "fx sea underlay" : "fx sea scene"), "  in the pass meant for it");
                ok &= expect(scene_passes == (lid ? 1 : 2),
                             lid ? "  the scene is one render pass" : "  the copy cuts the scene in two");
            }
        }
        uint32_t worst = 0;
        const uint32_t differing = differing_pixels(pictures[0], pictures[1], worst);
        std::printf("     drawn on its own / copied from the scene: %u pixels differ by more than 2 (worst %u)\n",
                    differing, worst);
        ok &= expect(differing == 0, "what lies behind the water is the scene's picture");
    }
    scene.water = {};
    return ok;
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
    SDL_Window *window = SDL_CreateWindow("sea_edge_check", 0, 0, kWidth, kHeight, 0);
    if (!window || !shim::Context::instance().init(window, kWidth, kHeight, false))
    {
        std::fprintf(stderr, "FAIL: no OpenGL ES window: %s\n", SDL_GetError());
        return 1;
    }
    host_check::UseDepthStencilFromEnvironment();
    bool ok = true;
    {
        D3DPRESENT_PARAMETERS params{};
        params.BackBufferWidth = kWidth;
        params.BackBufferHeight = kHeight;
        auto *device = new Device(window, params);
        {
            Scene scene(*device);
            // The render scale and MSAA of «Высокая» stay: the capture must match the scene store, edge pixels
            // multisampled. The specular is left out (no sun here).
            const Picture soft = settled(scene, {{"fx_sea_soft_edges", 1}});
            ok &= expect(render::CurrentEffects().summary.find("sea=") != std::string::npos, "«Высокая» active");
            if (bgfx::getRendererType() == bgfx::RendererType::Vulkan)
                ok &= sea_pass_traffic(scene);
            const Picture hard = settled(scene, {{"fx_sea_soft_edges", 0}});
            uint32_t worst = 0, differing = 0, sea = 0;
            for (size_t i = 0; i < soft.size(); i += 4)
            {
                uint32_t d = 0;
                for (int ch = 0; ch < 3; ++ch)
                    d = std::max<uint32_t>(d, std::abs(int(soft[i + ch]) - int(hard[i + ch])));
                worst = std::max(worst, d);
                differing += d > 2;
                // Water: neither the magenta under it nor the grey post.
                const uint8_t *p = &hard[i];
                sea += !(p[0] > 200 && p[2] > 200 && p[1] < 80) &&
                       !(std::abs(p[0] - p[1]) < 12 && std::abs(p[1] - p[2]) < 12);
            }
            std::printf("     soft edges on/off: %u pixels differ by more than 2 (worst %u), %u water pixels\n",
                        differing, worst, sea);
            ok &= expect(sea > kWidth * kHeight / 4, "the sea is drawn below the horizon");
            ok &= expect(differing == 0, "soft edges fade no water next to an object in front of the sea");
            // The GPU surface with the soft edges on (their capture comes right before the first sea draw).
            const Picture gpu = settled(scene, {{"fx_sea_soft_edges", 1}}, true);
            uint32_t gpu_worst = 0;
            const uint32_t gpu_differing = differing_pixels(gpu, soft, gpu_worst);
            std::printf("     GPU surface / CPU surface with soft edges: %u pixels differ by more than 2 (worst %u)\n",
                        gpu_differing, gpu_worst);
            ok &=
                expect(gpu_differing == 0, "the sea displaced on the GPU draws the CPU's sea behind the depth capture");
            ok &= covered_frames(scene, gpu);
            ok &= shows_over_bed(scene);
            ok &= behind_the_water(scene);
        }
        device->Release();
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::printf("%s: sea_edge_check\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
