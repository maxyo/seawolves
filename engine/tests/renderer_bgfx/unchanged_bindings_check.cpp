// What bgfx keeps between draws (patches/bgfx-z*.patch) never outlives what it was made from: the views, samplers and
// descriptor sets of Vulkan, the attributes, samplers and textures of OpenGL ES, the uniforms of both.
//
// Every frame draws a grid of quads through the shim. A quad shows one texel of a two-texel texture times a factor:
// its texture coordinate lies past the texture's edge, so the addressing mode decides which texel. Between the frames
// textures and vertex buffers are released and made again (their handles come back for other contents) or written
// again. The order is a fixed pseudo-random one, long enough for the sets to be used past the frames in flight. Every
// quad of every frame must show its own colour.
#include "device.hpp"
#include "check_backend.hpp"

#include <SDL2/SDL.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

using namespace storm;
using shim::Device;

namespace
{

constexpr uint32_t kSize = 64, kGrid = 4, kQuads = kGrid * kGrid, kFrames = 120;

void check(HRESULT result, const char *what)
{
    if (FAILED(result))
    {
        std::fprintf(stderr, "FAIL: %s returned 0x%08x\n", what, static_cast<unsigned>(result));
        std::exit(1);
    }
}

struct Vertex
{
    float x, y, z;
    uint32_t diffuse;
    float u, v;
};
constexpr uint32_t kFormat = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;

struct Texture
{
    shim::Texture2D *texture = nullptr;
    std::array<uint32_t, 2> texels{};
};

// Small buffers share bgfx's (BGFX_CONFIG_DYNAMIC_VERTEX_BUFFER_SIZE, 3 MB each); a larger one has a buffer of the
// backend for itself, deleted with it.
constexpr uint32_t kOwnBytes = (3 << 20) + (64 << 10);

// One quad's place and texture coordinate.
struct Buffer
{
    shim::VertexBuffer *buffer = nullptr;
    uint32_t cell = 0;
    float u = 0;
};

class Scene
{
  public:
    explicit Scene(Device &device) : d_(device)
    {
        check(d_.CreateRenderTarget(kSize, kSize, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target_, nullptr),
              "CreateRenderTarget");
        check(d_.CreateOffscreenPlainSurface(kSize, kSize, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &readback_, nullptr),
              "CreateOffscreenPlainSurface");
        check(d_.GetRenderTarget(0, &back_), "GetRenderTarget");
        for (Texture &texture : textures_)
            make(texture);
        for (uint32_t i = 0; i < kQuads; ++i)
            make(buffers_[i], i);
    }
    ~Scene()
    {
        for (Texture &texture : textures_)
            texture.texture->Release();
        for (Buffer &buffer : buffers_)
            buffer.buffer->Release();
        target_->Release();
        readback_->Release();
        back_->Release();
    }

    // The number of quads that show another colour than theirs.
    int frame(uint32_t number)
    {
        std::array<uint32_t, kQuads> expected{};
        check(d_.BeginScene(), "BeginScene");
        check(d_.SetRenderTarget(0, target_), "SetRenderTarget");
        check(d_.SetDepthStencilSurface(nullptr), "SetDepthStencilSurface");
        check(d_.Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000, 1.0f, 0), "Clear");
        D3DMATRIX identity{};
        identity.m[0][0] = identity.m[1][1] = identity.m[2][2] = identity.m[3][3] = 1.0f;
        d_.SetTransform(D3DTS_WORLD, &identity);
        d_.SetTransform(D3DTS_VIEW, &identity);
        d_.SetTransform(D3DTS_PROJECTION, &identity);
        d_.SetRenderState(D3DRS_ZENABLE, FALSE);
        d_.SetRenderState(D3DRS_LIGHTING, FALSE);
        d_.SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        d_.SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        d_.SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        d_.SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_TFACTOR);
        d_.SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
        d_.SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
        d_.SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        d_.SetFVF(kFormat);
        for (const Buffer &quad : buffers_)
        {
            const Texture &texture = textures_[random_() % textures_.size()];
            const bool wrap = random_() % 2;
            const uint32_t factor = kFactors[random_() % kFactors.size()];
            d_.SetTexture(0, texture.texture);
            d_.SetSamplerState(0, D3DSAMP_ADDRESSU, wrap ? D3DTADDRESS_WRAP : D3DTADDRESS_CLAMP);
            d_.SetSamplerState(0, D3DSAMP_ADDRESSV, wrap ? D3DTADDRESS_WRAP : D3DTADDRESS_CLAMP);
            d_.SetRenderState(D3DRS_TEXTUREFACTOR, factor);
            check(d_.SetStreamSource(0, quad.buffer, 0, sizeof(Vertex)), "SetStreamSource");
            check(d_.DrawPrimitive(D3DPT_TRIANGLELIST, 0, 2), "DrawPrimitive");
            const float u = wrap ? quad.u - static_cast<float>(static_cast<int>(quad.u)) : std::min(quad.u, 0.99f);
            expected[quad.cell] = modulate(texture.texels[u < 0.5f ? 0 : 1], factor);
        }
        check(d_.EndScene(), "EndScene");
        check(d_.GetRenderTargetData(target_, readback_), "GetRenderTargetData");
        const int wrong = compare(number, expected);
        check(d_.SetRenderTarget(0, back_), "SetRenderTarget(back)");
        check(d_.Present(), "Present");
        change();
        return wrong;
    }

  private:
    static constexpr std::array<uint32_t, 3> kFactors{0xFFFFFFFF, 0xFF80FF80, 0xFFFF8040};

    static uint32_t modulate(uint32_t a, uint32_t b)
    {
        uint32_t out = 0;
        for (int shift = 0; shift < 24; shift += 8)
            out |= ((a >> shift & 0xFF) * (b >> shift & 0xFF) / 255) << shift;
        return out;
    }
    void write(Texture &texture)
    {
        for (uint32_t &texel : texture.texels)
            texel = 0xFF000000 | (random_() & 0xFFFFFF);
        D3DLOCKED_RECT rect;
        check(texture.texture->LockRect(0, &rect, nullptr, 0), "LockRect");
        std::memcpy(rect.pBits, texture.texels.data(), sizeof(texture.texels));
        texture.texture->UnlockRect(0);
    }
    void make(Texture &texture)
    {
        check(d_.CreateTexture(2, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture.texture, nullptr),
              "CreateTexture");
        write(texture);
    }
    void make(Buffer &quad, uint32_t cell)
    {
        quad.cell = cell;
        quad.u = 1.25f + 0.5f * static_cast<float>(random_() % 2);
        const float step = 2.0f / kGrid;
        const float x0 = -1.0f + step * static_cast<float>(cell % kGrid);
        const float y0 = 1.0f - step * static_cast<float>(cell / kGrid);
        const float x1 = x0 + step, y1 = y0 - step;
        const auto at = [&](float x, float y) { return Vertex{x, y, 0.5f, 0xFFFFFFFF, quad.u, 0.5f}; };
        const Vertex vertices[6] = {at(x0, y0), at(x1, y0), at(x0, y1), at(x0, y1), at(x1, y0), at(x1, y1)};
        const uint32_t bytes = cell < 4 ? kOwnBytes : sizeof(vertices);
        check(d_.CreateVertexBuffer(bytes, D3DUSAGE_WRITEONLY, kFormat, D3DPOOL_DEFAULT, &quad.buffer, nullptr),
              "CreateVertexBuffer");
        void *data = nullptr;
        check(quad.buffer->Lock(0, 0, &data, 0), "Lock");
        std::memcpy(data, vertices, sizeof(vertices));
        quad.buffer->Unlock();
    }
    // Between two frames: some textures and buffers become others, one texture gets new texels.
    void change()
    {
        for (int i = 0; i < 2; ++i)
        {
            Texture &texture = textures_[random_() % textures_.size()];
            texture.texture->Release();
            make(texture);
        }
        write(textures_[random_() % textures_.size()]);
        const uint32_t first = random_() % kQuads, second = random_() % kQuads;
        buffers_[first].buffer->Release();
        if (second != first)
            buffers_[second].buffer->Release();
        const uint32_t a = buffers_[first].cell, b = buffers_[second].cell;
        make(buffers_[first], b);
        if (second != first)
            make(buffers_[second], a);
    }
    int compare(uint32_t number, const std::array<uint32_t, kQuads> &expected)
    {
        D3DLOCKED_RECT locked;
        check(readback_->LockRect(&locked, nullptr, D3DLOCK_READONLY), "LockRect(readback)");
        int wrong = 0;
        for (uint32_t i = 0; i < kQuads; ++i)
        {
            constexpr uint32_t cell = kSize / kGrid;
            const auto *pixel = static_cast<const uint8_t *>(locked.pBits) +
                                (i / kGrid * cell + cell / 2) * locked.Pitch + (i % kGrid * cell + cell / 2) * 4;
            bool same = true;
            for (int k = 0; k < 3; ++k)
                same &= std::abs(int(pixel[k]) - int(expected[i] >> (8 * k) & 0xFF)) <= 2;
            if (!same && ++wrong == 1)
                std::printf("frame %u: quad %u shows %02x%02x%02x, expected %06x\n", number, i, pixel[2], pixel[1],
                            pixel[0], expected[i]);
        }
        readback_->UnlockRect();
        return wrong;
    }

    Device &d_;
    shim::Surface *target_ = nullptr, *readback_ = nullptr, *back_ = nullptr;
    std::minstd_rand random_{1};
    std::array<Texture, 5> textures_;
    std::array<Buffer, kQuads> buffers_;
};

} // namespace

int main()
{
    if (SDL_Init(SDL_INIT_VIDEO) != 0)
    {
        std::fprintf(stderr, "FAIL: SDL video: %s (an X display is needed)\n", SDL_GetError());
        return 1;
    }
    host_check::UseBackendFromEnvironment();
    SDL_Window *window = SDL_CreateWindow("unchanged_bindings_check", 0, 0, kSize, kSize, 0);
    if (!window || !shim::Context::instance().init(window, kSize, kSize, false))
    {
        std::fprintf(stderr, "FAIL: no window of the backend: %s\n", SDL_GetError());
        return 1;
    }
    int wrong = 0;
    {
        D3DPRESENT_PARAMETERS params{};
        params.BackBufferWidth = kSize;
        params.BackBufferHeight = kSize;
        auto *device = new Device(window, params);
        {
            Scene scene(*device);
            for (uint32_t number = 0; number < kFrames; ++number)
                wrong += scene.frame(number);
        }
        device->Release();
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::printf("%s: %d of %u quads show another colour than theirs\n", wrong ? "FAIL" : "PASS", wrong,
                kFrames * kQuads);
    return wrong ? 1 : 0;
}
