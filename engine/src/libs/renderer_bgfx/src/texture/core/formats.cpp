#include "formats.hpp"
#include "storm/render/log.hpp"

#include <bimg/bimg.h>
#include <bimg/encode.h>
#include <bx/allocator.h>
#include <bx/error.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace storm::texture
{
namespace
{
uint16_t read16(const uint8_t *p)
{
    return uint16_t(p[0] | p[1] << 8);
}
uint32_t read32(const uint8_t *p)
{
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
bx::DefaultAllocator allocator; // stateless (malloc); shared by the transcode workers
} // namespace

uint32_t dxt_d3d_format(DxtFormat format)
{
    switch (format)
    {
    case DxtFormat::Bc1:
        return 0x31545844;
    case DxtFormat::Bc2:
        return 0x33545844;
    case DxtFormat::Bc3:
        return 0x35545844;
    case DxtFormat::Bc4:
        return 0x31495441;
    case DxtFormat::Bc7:
        return 0x20374342;
    }
    return 0;
}

size_t dxt_payload_size(const Layout &layout)
{
    size_t total = 0;
    for (uint32_t level = 0; level < layout.levels; ++level)
        total += dxt_level_size(layout.format, layout.level_width(level), layout.level_height(level));
    return total * layout.faces;
}

bool bc1_block_has_transparency(const uint8_t *block)
{
    if (read16(block) > read16(block + 2))
        return false;
    const uint32_t indices = read32(block + 4);
    // a texel uses index 3 when both of its bits are set
    return (indices & indices >> 1 & 0x55555555u) != 0;
}

bool bc1_has_transparency(const uint8_t *data, size_t size)
{
    for (size_t offset = 0; offset + 8 <= size; offset += 8)
        if (bc1_block_has_transparency(data + offset))
            return true;
    return false;
}

void decode_level(DxtFormat format, const uint8_t *src, uint32_t width, uint32_t height, uint8_t *rgba)
{
    const uint32_t aligned_width = blocks_x(width) * 4, aligned_height = blocks_x(height) * 4;
    bimg::imageDecodeToRgba8(&allocator, rgba, src, aligned_width, aligned_height, aligned_width * 4,
                             d3d_format(dxt_d3d_format(format)).format);
}

bool same_blocks(DxtFormat source, GpuFormat format)
{
    return (source == DxtFormat::Bc1 && format == GpuFormat::Bc1) ||
           (source == DxtFormat::Bc2 && format == GpuFormat::Bc2) ||
           (source == DxtFormat::Bc3 && format == GpuFormat::Bc3);
}

GpuFormat choose_gpu_format(DxtFormat format, const uint8_t *payload, size_t size, bool bc)
{
    if (bc)
        return format == DxtFormat::Bc1 ? GpuFormat::Bc1 : format == DxtFormat::Bc2 ? GpuFormat::Bc2 : GpuFormat::Bc3;
    if (format != DxtFormat::Bc1)
        return GpuFormat::Etc2Rgba8;
    return bc1_has_transparency(payload, size) ? GpuFormat::Etc2Rgba8 : GpuFormat::Etc2Rgb8;
}

D3dFormat d3d_format(uint32_t d3d)
{
    switch (d3d)
    {
    case 21: // A8R8G8B8: B, G, R, A in memory
        return {bimg::TextureFormat::BGRA8, false};
    case 22: // X8R8G8B8
        return {bimg::TextureFormat::BGRA8, true};
    case 23: // R5G6B5: R in the top bits, as bimg's B5G6R5
        return {bimg::TextureFormat::B5G6R5, false};
    case 25: // A1R5G5B5
        return {bimg::TextureFormat::BGR5A1, false};
    case 26: // A4R4G4B4
        return {bimg::TextureFormat::BGRA4, false};
    case 32: // A8B8G8R8: R first (the video frames)
        return {bimg::TextureFormat::RGBA8, false};
    case 112: // G16R16F (the sea's mean slopes)
        return {bimg::TextureFormat::RG16F, false};
    case 113: // A16B16G16R16F (the sea's wave field samples)
        return {bimg::TextureFormat::RGBA16F, false};
    case 116: // A32B32G32R32F (the bone palettes, the sea's wave field)
        return {bimg::TextureFormat::RGBA32F, false};
    case 0x31545844: // 'DXT1'
        return {bimg::TextureFormat::BC1, false};
    case 0x32545844: // 'DXT2', 'DXT3'
    case 0x33545844:
        return {bimg::TextureFormat::BC2, false};
    case 0x34545844: // 'DXT4', 'DXT5'
    case 0x35545844:
        return {bimg::TextureFormat::BC3, false};
    case 0x31495441: // 'ATI1'
        return {bimg::TextureFormat::BC4, false};
    case 0x20374342: // 'BC7 '
        return {bimg::TextureFormat::BC7, false};
    }
    return {};
}

void set_opaque(bimg::TextureFormat::Enum format, uint8_t *texels, size_t count)
{
    if (format == bimg::TextureFormat::BGRA8 || format == bimg::TextureFormat::RGBA8)
        for (size_t i = 0; i < count; ++i)
            texels[i * 4 + 3] = 255;
}

size_t d3d_level_bytes(uint32_t d3d, uint32_t width, uint32_t height)
{
    const bimg::TextureFormat::Enum format = d3d_format(d3d).format;
    if (format == bimg::TextureFormat::Unknown)
        return 0;
    const bimg::ImageBlockInfo &block = bimg::getBlockInfo(format);
    if (bimg::isCompressed(format))
        return size_t(blocks_x(width)) * blocks_x(height) * block.blockSize;
    return size_t(width) * height * block.bitsPerPixel / 8;
}

bool tx_format_known(uint32_t format)
{
    switch (static_cast<TxFormat>(format))
    {
    case TxFormat::A8R8G8B8:
    case TxFormat::X8R8G8B8:
    case TxFormat::R5G6B5:
    case TxFormat::A1R5G5B5:
    case TxFormat::A4R4G4B4:
    case TxFormat::Dxt1:
    case TxFormat::Dxt3:
    case TxFormat::Dxt5:
        return true;
    }
    return false;
}

bool decode_rgba8(uint32_t d3d, const uint8_t *data, uint32_t width, uint32_t height, uint8_t *rgba)
{
    const D3dFormat format = d3d_format(d3d);
    if (format.format == bimg::TextureFormat::Unknown || format.format == bimg::TextureFormat::RGBA32F)
        return false;
    if (bimg::isCompressed(format.format))
    {
        // the decoder writes whole 4x4 blocks; keep the visible width x height part
        const uint32_t aligned_width = blocks_x(width) * 4, aligned_height = blocks_x(height) * 4;
        std::vector<uint8_t> blocks(size_t(aligned_width) * aligned_height * 4);
        bimg::imageDecodeToRgba8(&allocator, blocks.data(), data, aligned_width, aligned_height, aligned_width * 4,
                                 format.format);
        for (uint32_t y = 0; y < height; ++y)
            memcpy(rgba + size_t(y) * width * 4, blocks.data() + size_t(y) * aligned_width * 4, size_t(width) * 4);
    }
    else
        bimg::imageDecodeToRgba8(&allocator, rgba, data, width, height, width * 4, format.format);
    if (format.opaque)
        set_opaque(bimg::TextureFormat::RGBA8, rgba, size_t(width) * height);
    return true;
}

namespace
{
// The transparent texels (index 3 of the three-colour mode) of a BC1 block, a bit each. Without a branch, so that a
// compiler can test several blocks at once.
inline uint32_t bc1_holes(const uint8_t *src)
{
    const uint32_t ends = read32(src), indices = read32(src + 4);
    const uint32_t three_colours = (ends & 0xffffu) <= (ends >> 16) ? 0x55555555u : 0u;
    return indices & indices >> 1 & three_colours;
}
// The sixteen 3-bit alpha indices of a BC3 block.
inline uint64_t bc3_alpha_indices(const uint8_t *src)
{
    return uint64_t(read16(src + 2)) | uint64_t(read32(src + 4)) << 16;
}
// Every alpha of a BC3 block is 255. Between two ends of which one is lower no value rounds up to 255, so the texels
// show an end of 255 themselves (index 0 or 1), lie between two of them (2..5), or are the six-value mode's own 255
// (index 7; its index 6 is 0).
inline bool bc3_opaque(const uint8_t *src)
{
    const uint64_t indices = bc3_alpha_indices(src);
    if (src[0] > src[1])
        return src[0] == 255 && indices == 0;
    constexpr uint64_t kEach = 0x249249249249ull; // the lowest bit of each index
    const uint64_t low = indices & kEach, middle = indices >> 1 & kEach, high = indices >> 2 & kEach;
    if (src[1] != 255)
        return (low & middle & high) == kEach;
    if (src[0] != 255)
        return low == kEach && middle == high;
    return (high & middle & ~low) == 0;
}
} // namespace

bool alpha_opaque(uint32_t d3d, const uint8_t *data, uint32_t width, uint32_t height)
{
    const D3dFormat format = d3d_format(d3d);
    if (format.opaque || format.format == bimg::TextureFormat::B5G6R5)
        return true;
    if (format.format != bimg::TextureFormat::BC1 && format.format != bimg::TextureFormat::BC2 &&
        format.format != bimg::TextureFormat::BC3)
    {
        std::vector<uint8_t> alpha(size_t(width) * height);
        return decode_alpha8(d3d, data, width, height, alpha.data()) &&
               std::all_of(alpha.begin(), alpha.end(), [](uint8_t a) { return a == 255; });
    }
    // A block's padding texels count too: a level that ends inside a block is at worst reported as not opaque.
    const size_t blocks = size_t(blocks_x(width)) * blocks_x(height);
    if (format.format == bimg::TextureFormat::BC1)
    {
        constexpr size_t kAtOnce = 64;
        for (size_t first = 0; first < blocks; first += kAtOnce)
        {
            uint32_t holes = 0;
            for (size_t b = first, end = std::min(first + kAtOnce, blocks); b < end; ++b)
                holes |= bc1_holes(data + b * 8);
            if (holes != 0)
                return false;
        }
        return true;
    }
    // Encoders write one alpha half for most opaque blocks: a repeat of the last one passed is opaque too.
    uint64_t passed = 0;
    for (size_t b = 0; b < blocks; ++b)
    {
        const uint8_t *src = data + b * 16;
        uint64_t alpha;
        memcpy(&alpha, src, sizeof(alpha));
        if (alpha == passed && b != 0)
            continue;
        if (format.format == bimg::TextureFormat::BC2 ? alpha != ~uint64_t(0) : !bc3_opaque(src))
            return false;
        passed = alpha;
    }
    return true;
}

bool decode_alpha8(uint32_t d3d, const uint8_t *data, uint32_t width, uint32_t height, uint8_t *alpha)
{
    const D3dFormat format = d3d_format(d3d);
    if (format.format == bimg::TextureFormat::Unknown || format.format == bimg::TextureFormat::RGBA32F)
        return false;
    const size_t texels = size_t(width) * height;
    if (format.opaque || format.format == bimg::TextureFormat::B5G6R5)
    {
        std::fill_n(alpha, texels, uint8_t(255));
        return true;
    }
    switch (format.format)
    {
    case bimg::TextureFormat::BGRA8:
    case bimg::TextureFormat::RGBA8:
        for (size_t i = 0; i < texels; ++i)
            alpha[i] = data[i * 4 + 3];
        return true;
    case bimg::TextureFormat::BGRA4: // A in the top nibble
        for (size_t i = 0; i < texels; ++i)
            alpha[i] = uint8_t((read16(data + i * 2) >> 12) * 17);
        return true;
    case bimg::TextureFormat::BGR5A1: // A in the top bit
        for (size_t i = 0; i < texels; ++i)
            alpha[i] = read16(data + i * 2) & 0x8000u ? 255 : 0;
        return true;
    case bimg::TextureFormat::BC1:
    case bimg::TextureFormat::BC2:
    case bimg::TextureFormat::BC3:
        break;
    default: {
        // Not a format of the game's files: the whole decode, its alpha kept.
        std::vector<uint8_t> rgba(texels * 4);
        if (!decode_rgba8(d3d, data, width, height, rgba.data()))
            return false;
        for (size_t i = 0; i < texels; ++i)
            alpha[i] = rgba[i * 4 + 3];
        return true;
    }
    }
    // The block formats, as bimg decodes them (image.cpp decodeBlockDxt1 / decodeBlockDxt23A / decodeBlockDxt45A).
    const uint32_t bw = blocks_x(width), bh = blocks_x(height);
    const size_t block_bytes = format.format == bimg::TextureFormat::BC1 ? 8 : 16;
    uint8_t block[16];
    for (uint32_t by = 0; by < bh; ++by)
        for (uint32_t bx = 0; bx < bw; ++bx)
        {
            const uint8_t *src = data + (size_t(by) * bw + bx) * block_bytes;
            if (format.format == bimg::TextureFormat::BC1)
            {
                const bool holes = bc1_holes(src) != 0;
                const uint32_t indices = holes ? read32(src + 4) : 0;
                for (int i = 0; i < 16; ++i)
                    block[i] = (indices >> (2 * i) & 3u) == 3u ? 0 : 255;
            }
            else if (format.format == bimg::TextureFormat::BC2)
                for (int i = 0; i < 16; ++i)
                    block[i] = uint8_t(((src[i >> 1] >> ((i & 1) * 4)) & 0xfu) * 17);
            else if (const uint64_t indices = bc3_alpha_indices(src); indices == 0)
                std::fill_n(block, 16, src[0]);
            else
            {
                const uint32_t a0 = src[0], a1 = src[1];
                uint8_t palette[8] = {uint8_t(a0), uint8_t(a1)};
                if (a0 > a1)
                    for (uint32_t k = 1; k < 7; ++k)
                        palette[k + 1] = uint8_t(((7 - k) * a0 + k * a1) / 7);
                else
                {
                    for (uint32_t k = 1; k < 5; ++k)
                        palette[k + 1] = uint8_t(((5 - k) * a0 + k * a1) / 5);
                    palette[6] = 0;
                    palette[7] = 255;
                }
                for (int i = 0; i < 16; ++i)
                    block[i] = palette[(indices >> (3 * i)) & 7u];
            }
            const size_t across = std::min(width - bx * 4, 4u);
            for (uint32_t y = 0; y < 4 && by * 4 + y < height; ++y)
                std::copy_n(block + y * 4, across, alpha + size_t(by * 4 + y) * width + bx * 4);
        }
    return true;
}

namespace
{
// Encodes RGBA8 with bimg (etcpak inside); an encoder error is a programming error (sizes and formats are ours).
void encode(bimg::TextureFormat::Enum dst, const uint8_t *rgba, uint32_t width, uint32_t height, uint8_t *out,
            bimg::Quality::Enum quality = bimg::Quality::Default)
{
    bx::Error error;
    bimg::imageEncodeFromRgba8(&allocator, out, rgba, width, height, 1, dst, quality, &error);
    if (!error.isOk())
    {
        render::Fatal("bimg encode to format {} failed: {}", int(dst),
                      std::string_view(error.getMessage().getCPtr(), error.getMessage().getLength()));
    }
}
} // namespace

void encode_eac(EacFormat format, const uint8_t *texels, uint32_t width, uint32_t height, uint8_t *out)
{
    // Widened to RGBA8 here: bimg's own R8/RG8 input path converts every texel through floats, ~1.5x the time of
    // the whole encode.
    const uint32_t channels = eac_channels(format);
    const size_t count = size_t(width) * height;
    thread_local std::vector<uint32_t> rgba; // reused: the chains of a texture encode level after level
    rgba.resize(count);
    if (channels == 1)
        for (size_t i = 0; i < count; ++i)
            rgba[i] = texels[i];
    else
        for (size_t i = 0; i < count; ++i)
            rgba[i] = uint32_t(texels[i * 2]) | uint32_t(texels[i * 2 + 1])
                                                    << 8; // R, G first in memory (little-endian)
    encode(format == EacFormat::R11 ? bimg::TextureFormat::EACR11 : bimg::TextureFormat::EACRG11,
           reinterpret_cast<const uint8_t *>(rgba.data()), width, height, out);
}

std::vector<uint8_t> encode_eac_chain(EacFormat format, const uint8_t *texels, uint32_t width, uint32_t height,
                                      uint32_t levels)
{
    size_t total = 0;
    for (uint32_t level = 0, w = width, h = height; level < levels;
         ++level, w = std::max(w / 2, 1u), h = std::max(h / 2, 1u))
        total += size_t(blocks_x(w)) * blocks_x(h) * eac_block_bytes(format);
    std::vector<uint8_t> out(total);
    size_t in = 0, at = 0;
    for (uint32_t level = 0, w = width, h = height; level < levels;
         ++level, w = std::max(w / 2, 1u), h = std::max(h / 2, 1u))
    {
        encode_eac(format, texels + in, w, h, out.data() + at);
        in += size_t(w) * h * eac_channels(format);
        at += size_t(blocks_x(w)) * blocks_x(h) * eac_block_bytes(format);
    }
    return out;
}

void encode_gpu(GpuFormat format, const uint8_t *rgba, uint32_t aligned_width, uint32_t aligned_height, uint8_t *out)
{
    static constexpr bimg::TextureFormat::Enum kFormats[] = {bimg::TextureFormat::Unknown, bimg::TextureFormat::ETC2,
                                                             bimg::TextureFormat::ETC2A,   bimg::TextureFormat::BC1,
                                                             bimg::TextureFormat::BC2,     bimg::TextureFormat::BC3};
    // libsquish's range fit for BC: its cluster fit takes seconds per large texture on a phone core, and only the mips
    // are encoded (the game's top level stays as it is).
    encode(kFormats[static_cast<int>(format)], rgba, aligned_width, aligned_height, out,
           is_etc2(format) ? bimg::Quality::Default : bimg::Quality::Fastest);
}

void encode_gpu_level(GpuFormat format, const uint8_t *rgba, uint32_t width, uint32_t height, uint8_t *out)
{
    const uint32_t aw = blocks_x(width) * 4, ah = blocks_x(height) * 4;
    if (aw == width && ah == height)
    {
        encode_gpu(format, rgba, aw, ah, out);
        return;
    }
    std::vector<uint8_t> aligned(size_t(aw) * ah * 4);
    for (uint32_t y = 0; y < ah; ++y)
        for (uint32_t x = 0; x < aw; ++x)
            memcpy(aligned.data() + (size_t(y) * aw + x) * 4,
                   rgba + (size_t(std::min(y, height - 1)) * width + std::min(x, width - 1)) * 4, 4);
    encode_gpu(format, aligned.data(), aw, ah, out);
}

} // namespace storm::texture
