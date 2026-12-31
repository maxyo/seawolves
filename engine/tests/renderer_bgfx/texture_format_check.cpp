// The engine's texture formats on the GPU (OpenGL ES in an SDL window: needs an X display, e.g. xvfb-run): a 2D
// texture in every colour format of texture/core d3d_format, with a partial mip chain (created through the DDS
// container bimg writes), is drawn 1:1 (point sampling) into a render target and read back (GetRenderTargetData
// converts with bimg) into an A8R8G8B8 and an R5G6B5 surface. The picture must be the texels as texture::decode_rgba8
// reads them: the D3D bytes uploaded natively (or converted by bgfx where the GPU lacks the format), the X formats with
// alpha 1. Then the texture is locked and rewritten (the shim's update path) and must show the new texels.
// BC7 is also drawn from its copy in BC3 or ETC2, which every GPU of the tier samples.
// The float formats (the bone palettes, the sea's field and slopes) are made on the GPU in the format the table names
// and their texels, values in 0..1, must read back as they are in the channels the format has.
// --bc4-r8: only BC4, with texture_compression=etc2, where the shim decodes it to R8 as on GPUs without BC4.
#include "device.hpp"
#include "texture/core/formats.hpp"

#include "check_backend.hpp"
#include "half_float.hpp"
#include "storm/render/texture_cache.hpp"

#include <SDL2/SDL.h>
#include <bx/allocator.h>

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <span>
#include <vector>

using namespace storm;
using storm::shim::Device;

namespace
{
constexpr uint32_t kSize = 16, kLevels = 3; // a full chain would have 5 levels

void check(HRESULT result, const char *what)
{
    if (FAILED(result))
    {
        std::fprintf(stderr, "FAIL: %s returned 0x%08x\n", what, static_cast<unsigned>(result));
        std::exit(1);
    }
}

// Level 0 texels of `format`, a different pattern per `seed`: every byte varies, so channel swaps show.
std::vector<uint8_t> pattern(D3DFORMAT format, uint32_t seed)
{
    std::vector<uint8_t> bytes(texture::d3d_level_bytes(static_cast<uint32_t>(format), kSize, kSize));
    for (size_t i = 0; i < bytes.size(); ++i)
        bytes[i] = static_cast<uint8_t>((i * 37 + seed * 101 + (i >> 4) * 13) ^ (i >> 3));
    if (format == D3DFMT_DXT1) // keep every block in its 4-colour mode (no punch-through alpha)
        for (size_t block = 0; block + 8 <= bytes.size(); block += 8)
            if (bytes[block] | bytes[block + 1] << 8 <= (bytes[block + 2] | bytes[block + 3] << 8))
                std::swap(bytes[block], bytes[block + 2]), std::swap(bytes[block + 1], bytes[block + 3]),
                    bytes[block] |= 1;
    // One colour a block (mode 6, both ends of 7 bits the same, their low bits 1), which its BC3 or ETC2 copy keeps.
    if (format == D3DFMT_BC7)
        for (size_t block = 0; block + 16 <= bytes.size(); block += 16)
        {
            uint64_t ends = uint64_t(1) << 6 | uint64_t(1) << 63;
            for (int c = 0; c < 4; ++c)
                ends |= uint64_t(bytes[block + c] & 127u) * (1u | 1u << 7) << (7 + 14 * c);
            const uint64_t rest = 1;
            std::memcpy(&bytes[block], &ends, 8);
            std::memcpy(&bytes[block + 8], &rest, 8);
        }
    return bytes;
}

class Harness
{
  public:
    explicit Harness(Device &device) : d_(device)
    {
        check(d_.CreateRenderTarget(kSize, kSize, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target_, nullptr),
              "CreateRenderTarget");
        check(d_.CreateOffscreenPlainSurface(kSize, kSize, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &readback_, nullptr),
              "CreateOffscreenPlainSurface(A8R8G8B8)");
        check(d_.CreateOffscreenPlainSurface(kSize, kSize, D3DFMT_R5G6B5, D3DPOOL_SYSTEMMEM, &readback565_, nullptr),
              "CreateOffscreenPlainSurface(R5G6B5)");
    }
    ~Harness()
    {
        target_->Release();
        readback_->Release();
        readback565_->Release();
    }

    // Draws level 0 of `texture` 1:1 and returns the A8R8G8B8 and R5G6B5 readbacks.
    void draw(shim::Texture2D *texture, std::vector<uint8_t> &bgra, std::vector<uint8_t> &rgb565)
    {
        check(d_.BeginScene(), "BeginScene");
        check(d_.SetRenderTarget(0, target_), "SetRenderTarget");
        check(d_.SetDepthStencilSurface(nullptr), "SetDepthStencilSurface");
        check(d_.Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000, 1.0f, 0), "Clear");
        d_.SetRenderState(D3DRS_ZENABLE, FALSE);
        d_.SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        d_.SetRenderState(D3DRS_LIGHTING, FALSE);
        d_.SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        d_.SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
        d_.SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        d_.SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        d_.SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        d_.SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        d_.SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
        d_.SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
        d_.SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        d_.SetTexture(0, texture);
        struct Vertex
        {
            float x, y, z, rhw, u, v;
        };
        const float s = static_cast<float>(kSize) - 0.5f, o = -0.5f; // texel centres on pixel centres
        const Vertex quad[4] = {{o, o, 0, 1, 0, 0}, {s, o, 0, 1, 1, 0}, {o, s, 0, 1, 0, 1}, {s, s, 0, 1, 1, 1}};
        d_.SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
        check(d_.DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Vertex)), "draw");
        d_.SetTexture(0, nullptr);
        check(d_.EndScene(), "EndScene");
        check(d_.GetRenderTargetData(target_, readback_), "GetRenderTargetData(A8R8G8B8)");
        check(d_.GetRenderTargetData(target_, readback565_), "GetRenderTargetData(R5G6B5)");
        bgra = read(readback_, 4);
        rgb565 = read(readback565_, 2);
        check(d_.Present(), "Present");
    }

  private:
    static std::vector<uint8_t> read(shim::Surface *surface, uint32_t bpp)
    {
        D3DLOCKED_RECT locked;
        check(surface->LockRect(&locked, nullptr, D3DLOCK_READONLY), "LockRect(readback)");
        std::vector<uint8_t> pixels(kSize * kSize * bpp);
        for (uint32_t y = 0; y < kSize; ++y)
            std::memcpy(&pixels[y * kSize * bpp], static_cast<uint8_t *>(locked.pBits) + y * locked.Pitch, kSize * bpp);
        surface->UnlockRect();
        return pixels;
    }

    Device &d_;
    shim::Surface *target_ = nullptr, *readback_ = nullptr, *readback565_ = nullptr;
};

void fill(shim::Texture2D *texture, D3DFORMAT format, uint32_t seed)
{
    for (uint32_t level = 0; level < kLevels; ++level)
    {
        const uint32_t size = kSize >> level;
        const std::vector<uint8_t> bytes =
            level == 0
                ? pattern(format, seed)
                : std::vector<uint8_t>(texture::d3d_level_bytes(static_cast<uint32_t>(format), size, size), 0x55);
        D3DLOCKED_RECT locked;
        check(texture->LockRect(level, &locked, nullptr, 0), "LockRect(texture)");
        std::memcpy(locked.pBits, bytes.data(), bytes.size()); // tightly packed: the shim's pitch is the row size
        texture->UnlockRect(level);
    }
}

// The picture of `bgra` (A8R8G8B8 readback) against the texels; `rgb565` against `bgra` converted by bimg.
bool compare(const char *name, D3DFORMAT format, uint32_t seed, const std::vector<uint8_t> &bgra,
             const std::vector<uint8_t> &rgb565)
{
    std::vector<uint8_t> expected(kSize * kSize * 4);
    texture::decode_rgba8(static_cast<uint32_t>(format), pattern(format, seed).data(), kSize, kSize, expected.data());
    static bx::DefaultAllocator allocator;
    // the R5G6B5 readback is the same picture as the A8R8G8B8 one, converted to the nearest 5/6-bit values
    std::vector<uint8_t> expected565(kSize * kSize * 2);
    bimg::imageConvert(&allocator, expected565.data(), bimg::TextureFormat::B5G6R5, bgra.data(),
                       bimg::TextureFormat::BGRA8, kSize, kSize, 1);
    uint32_t worst = 0, worst565 = 0;
    for (uint32_t i = 0; i < kSize * kSize; ++i)
    {
        const uint8_t got[4] = {bgra[i * 4 + 2], bgra[i * 4 + 1], bgra[i * 4 + 0], bgra[i * 4 + 3]};
        for (int c = 0; c < 4; ++c)
            worst = std::max<uint32_t>(worst, std::abs(int(got[c]) - int(expected[i * 4 + c])));
        worst565 = std::max<uint32_t>(worst565, rgb565[i * 2] != expected565[i * 2] ||
                                                    rgb565[i * 2 + 1] != expected565[i * 2 + 1]);
    }
    // 1/255: a GPU may round an 8-bit value through its float pipeline differently by one step. A hardware block
    // decoder interpolates DXT's two in-between colours its own way (NVIDIA: up to 4/255 from the reference; the
    // software rasterisers of CI decode exactly).
    const uint32_t tolerance = format == D3DFMT_DXT1 || format == D3DFMT_DXT3 || format == D3DFMT_DXT5 ||
                                       format == D3DFMT_ATI1 || format == D3DFMT_BC7
                                   ? 5
                                   : 1;
    const bool ok = worst <= tolerance && worst565 == 0;
    std::printf("%s %s: worst channel difference %u/255, R5G6B5 readback %s\n", ok ? "PASS" : "FAIL", name, worst,
                worst565 ? "differs" : "equal");
    return ok;
}
// The float formats: level 0 holds channel values k/255 (a different k per texel, channel and seed), the other levels
// zeros. Returns the values the readback must show per texel in RGBA (only the format's channels are compared).
struct FloatFormat
{
    D3DFORMAT format;
    const char *name;
    int channels;
    bool full; // 32-bit floats, else 16-bit
};

std::vector<float> fill_float(shim::Texture2D *texture, const FloatFormat &f, uint32_t seed)
{
    std::vector<float> values(kSize * kSize * 4, 0.0f);
    for (uint32_t level = 0; level < kLevels; ++level)
    {
        const uint32_t size = kSize >> level;
        std::vector<uint8_t> bytes(texture::d3d_level_bytes(static_cast<uint32_t>(f.format), size, size), 0);
        if (level == 0)
            for (uint32_t i = 0; i < size * size; ++i)
                for (int c = 0; c < f.channels; ++c)
                {
                    const float v = static_cast<float>((i * 29 + c * 71 + seed * 113) % 256) / 255.0f;
                    values[i * 4 + c] = v;
                    if (f.full)
                        std::memcpy(&bytes[(i * f.channels + c) * 4], &v, 4);
                    else
                    {
                        const uint16_t h = HalfFromFloat(v);
                        std::memcpy(&bytes[(i * f.channels + c) * 2], &h, 2);
                    }
                }
        D3DLOCKED_RECT locked;
        check(texture->LockRect(level, &locked, nullptr, 0), "LockRect(float texture)");
        std::memcpy(locked.pBits, bytes.data(), bytes.size());
        texture->UnlockRect(level);
    }
    return values;
}

bool compare_float(const char *name, const FloatFormat &f, const shim::Texture2D *texture,
                   const std::vector<float> &values, const std::vector<uint8_t> &bgra)
{
    const auto made = shim::store_of(const_cast<shim::Texture2D *>(texture))->gpu_format;
    const auto named =
        static_cast<bgfx::TextureFormat::Enum>(texture::d3d_format(static_cast<uint32_t>(f.format)).format);
    uint32_t worst = 0;
    for (uint32_t i = 0; i < kSize * kSize; ++i)
    {
        const uint8_t got[4] = {bgra[i * 4 + 2], bgra[i * 4 + 1], bgra[i * 4 + 0], bgra[i * 4 + 3]};
        for (int c = 0; c < f.channels; ++c)
            worst = std::max<uint32_t>(worst, std::abs(int(got[c]) - int(std::lround(values[i * 4 + c] * 255.0f))));
    }
    const bool ok = made == named && worst <= 1;
    std::printf("%s %s: GPU format %s the table's, worst channel difference %u/255\n", ok ? "PASS" : "FAIL", name,
                made == named ? "is" : "is NOT", worst);
    return ok;
}
} // namespace

int main(int argc, char **argv)
{
    const bool bc4_r8 = argc > 1 && std::strcmp(argv[1], "--bc4-r8") == 0;
    if (bc4_r8)
        render::ConfigureTextureCache({.mode = render::TextureCompression::Etc2});
    if (SDL_Init(SDL_INIT_VIDEO) != 0)
    {
        std::fprintf(stderr, "FAIL: SDL video: %s (an X display is needed)\n", SDL_GetError());
        return 1;
    }
    host_check::UseBackendFromEnvironment();
    SDL_Window *window = SDL_CreateWindow("texture_format_check", 0, 0, kSize, kSize, 0);
    if (!window || !shim::Context::instance().init(window, kSize, kSize, false))
    {
        std::fprintf(stderr, "FAIL: no OpenGL ES window: %s\n", SDL_GetError());
        return 1;
    }
    bool ok = true;
    {
        D3DPRESENT_PARAMETERS params{};
        params.BackBufferWidth = kSize;
        params.BackBufferHeight = kSize;
        auto *device = new Device(window, params);
        {
            Harness harness(*device);
            const struct
            {
                D3DFORMAT format;
                const char *name;
            } formats[] = {{D3DFMT_A8R8G8B8, "A8R8G8B8"}, {D3DFMT_X8R8G8B8, "X8R8G8B8"}, {D3DFMT_R5G6B5, "R5G6B5"},
                           {D3DFMT_A1R5G5B5, "A1R5G5B5"}, {D3DFMT_A4R4G4B4, "A4R4G4B4"}, {D3DFMT_A8B8G8R8, "A8B8G8R8"},
                           {D3DFMT_DXT1, "DXT1"},         {D3DFMT_ATI1, "BC4"},          {D3DFMT_BC7, "BC7"}};
            for (const auto &f : formats)
            {
                if (bc4_r8 && f.format != D3DFMT_ATI1)
                    continue;
                shim::Texture2D *texture = nullptr;
                check(device->CreateTexture(kSize, kSize, kLevels, 0, f.format, D3DPOOL_MANAGED, &texture, nullptr),
                      "CreateTexture");
                std::vector<uint8_t> bgra, rgb565;
                fill(texture, f.format, 1);
                harness.draw(texture, bgra, rgb565);
                char name[64];
                std::snprintf(name, sizeof(name), "%s created", f.name);
                ok &= compare(name, f.format, 1, bgra, rgb565);
                if (bc4_r8 && shim::store_of(texture)->gpu_format != bgfx::TextureFormat::R8)
                {
                    std::printf("FAIL: BC4 with texture_compression=etc2 is not decoded to R8\n");
                    ok = false;
                }
                if (f.format == D3DFMT_BC7) // drawn as it is until its copy in the GPU tier's format is made
                {
                    shim::store_of(texture)->settle();
                    harness.draw(texture, bgra, rgb565);
                    ok &= compare("BC7 transcoded", f.format, 1, bgra, rgb565);
                    if (const auto made = shim::store_of(texture)->gpu_format;
                        made != bgfx::TextureFormat::BC3 && made != bgfx::TextureFormat::ETC2A)
                    {
                        std::printf("FAIL: BC7 is transcoded to %s, not to BC3 or ETC2\n",
                                    bimg::getName(bimg::TextureFormat::Enum(made)));
                        ok = false;
                    }
                }
                // block formats drop their CPU copy once uploaded: a new lock recreates them, not updates
                if (!bimg::isCompressed(texture::d3d_format(static_cast<uint32_t>(f.format)).format))
                {
                    fill(texture, f.format, 2);
                    harness.draw(texture, bgra, rgb565);
                    std::snprintf(name, sizeof(name), "%s updated", f.name);
                    ok &= compare(name, f.format, 2, bgra, rgb565);
                }
                texture->Release();
            }
            const FloatFormat floats[] = {{D3DFMT_G16R16F, "G16R16F", 2, false},
                                          {D3DFMT_A16B16G16R16F, "A16B16G16R16F", 4, false},
                                          {D3DFMT_A32B32G32R32F, "A32B32G32R32F", 4, true}};
            for (const FloatFormat &f : bc4_r8 ? std::span<const FloatFormat>() : std::span<const FloatFormat>(floats))
            {
                shim::Texture2D *texture = nullptr;
                check(device->CreateTexture(kSize, kSize, kLevels, 0, f.format, D3DPOOL_MANAGED, &texture, nullptr),
                      "CreateTexture(float)");
                for (uint32_t seed = 1; seed <= 2; ++seed) // made, then updated
                {
                    const std::vector<float> values = fill_float(texture, f, seed);
                    std::vector<uint8_t> bgra, rgb565;
                    harness.draw(texture, bgra, rgb565);
                    char name[64];
                    std::snprintf(name, sizeof(name), "%s %s", f.name, seed == 1 ? "created" : "updated");
                    ok &= compare_float(name, f, texture, values, bgra);
                }
                texture->Release();
            }
        }
        device->Release();
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::printf(ok ? "PASS: every texture format reads back as its texels\n"
                   : "FAIL: a texture format reads back wrong\n");
    return ok ? 0 : 1;
}
