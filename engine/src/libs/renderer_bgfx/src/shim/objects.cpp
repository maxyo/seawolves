#include <atomic>
#include "device.hpp"
#include "perf.hpp"
#include "platform/system.hpp"
#include "storm/render/depth_stencil.hpp"
#include "texture_fades.hpp"
#include "texture_tier.hpp"

#include "../texture/core/mips.hpp"
#include "../texture/core/place_budget.hpp"
#include "../texture/core/service.hpp"

#include <bx/error.h>
#include <bx/readerwriter.h>

#include <algorithm>
#include <chrono>
#include <deque>
#include <span>
#include <utility>

namespace storm::shim
{

// ---------------------------------------------------------------------------
// formats
FormatInfo format_info(D3DFORMAT format)
{
    switch (static_cast<uint32_t>(format))
    {
    case D3DFMT_D16:
    case D3DFMT_D16_LOCKABLE:
        return {2, 0, true};
    case D3DFMT_D24S8:
    case D3DFMT_D24X8:
    case D3DFMT_D32:
    case D3DFMT_D24X4S4:
    case D3DFMT_D15S1:
        return {4, 0, true};
    default:
        break;
    }
    const bimg::TextureFormat::Enum texels = texture::d3d_format(static_cast<uint32_t>(format)).format;
    if (texels == bimg::TextureFormat::Unknown)
    {
        trap("unsupported D3DFORMAT (sized as 32-bit; texture/core d3d_format lists the supported ones)");
        return {4, 0, false};
    }
    const bimg::ImageBlockInfo &block = bimg::getBlockInfo(texels);
    if (bimg::isCompressed(texels))
        return {0, block.blockSize, false};
    return {static_cast<uint8_t>(block.bitsPerPixel / 8), 0, false};
}

// The float formats, made and filled as the game's texels are, without the image paths of the 8-bit ones.
bool raw_float(D3DFORMAT format)
{
    return format == D3DFMT_A32B32G32R32F || format == D3DFMT_A16B16G16R16F || format == D3DFMT_G16R16F;
}

uint32_t level_pitch(D3DFORMAT format, uint32_t width)
{
    const FormatInfo info = format_info(format);
    return info.block_bytes ? std::max(1u, (width + 3) / 4) * info.block_bytes : width * info.bytes_per_pixel;
}

uint32_t level_size(D3DFORMAT format, uint32_t width, uint32_t height)
{
    const FormatInfo info = format_info(format);
    return info.block_bytes ? level_pitch(format, width) * std::max(1u, (height + 3) / 4)
                            : level_pitch(format, width) * height;
}

// ---------------------------------------------------------------------------
// TexStore
TexStorePtr make_store(Device *device, TexKind kind, uint32_t width, uint32_t height, uint32_t depth, uint32_t levels,
                       DWORD usage, D3DFORMAT format, D3DPOOL pool)
{
    static std::atomic<uint64_t> next_serial{1};
    auto store = std::make_shared<TexStore>();
    store->serial = next_serial.fetch_add(1, std::memory_order_relaxed);
    store->device = device;
    store->kind = kind;
    store->width = std::max(1u, width);
    store->height = std::max(1u, height);
    store->depth = std::max(1u, depth);
    uint32_t full = 1;
    for (uint32_t size = std::max({store->width, store->height, kind == TexKind::Volume ? store->depth : 1u}); size > 1;
         size >>= 1)
        ++full;
    store->levels = levels == 0 ? full : std::min(levels, full);
    store->usage = usage;
    store->format = format;
    store->pool = pool;
    store->depth_stencil = (usage & D3DUSAGE_DEPTHSTENCIL) != 0 || format_info(format).depth;
    store->render_target = (usage & D3DUSAGE_RENDERTARGET) != 0;
    if (store->render_target || store->depth_stencil)
        store->levels =
            (usage & D3DUSAGE_AUTOGENMIPMAP) ? store->levels : std::min(store->levels, levels ? levels : 1u);
    store->subs.resize(static_cast<size_t>(store->faces()) * store->levels);
    return store;
}

TexStore::~TexStore()
{
    if (lookahead)
        lookahead->settle();
    for (const Sub &s : subs)
        perf_resize(&render::PerfCounters::texture_shadow_bytes, s.data.size(), 0);
    texture::Service::instance().release(transcode_job);
    texture::Service::instance().add_fallback_bytes(-fallback_bytes);
    if (bgfx::isValid(handle) && Context::instance().initialised())
    {
        if (device)
            device->purge_framebuffers(handle);
        bgfx::destroy(handle);
    }
}

uint8_t *TexStore::lock(uint32_t face, uint32_t level, uint32_t *pitch, uint32_t *slice_pitch, bool read_only)
{
    if (face >= faces() || level >= levels)
        return nullptr;
    if (lookahead)
    {
        lookahead->settle();
        if (!read_only)
            lookahead.reset(); // of other texels than it will have
    }
    if (source)
    {
        restore_levels();
        if (!read_only)
            source.reset(); // its contents are its own from here
    }
    Sub &s = sub(face, level);
    const uint32_t w = level_width(level), h = level_height(level);
    const uint32_t slice = level_size(format, w, h);
    const size_t total = static_cast<size_t>(slice) * level_depth(level);
    if (s.data.size() != total)
    {
        if (shadow_released)
            trap("lock of a texture whose CPU copy was released after upload (compressed or immutable; contents read "
                 "as zero)");
        perf_resize(&render::PerfCounters::texture_shadow_bytes, s.data.size(), total);
        s.data.assign(total, 0);
    }
    ++s.lock_count;
    s.written |= !read_only;
    opaque = opaque && read_only;
    if (pitch)
        *pitch = level_pitch(format, w);
    if (slice_pitch)
        *slice_pitch = slice;
    return s.data.data();
}

void TexStore::unlock(uint32_t face, uint32_t level)
{
    if (face >= faces() || level >= levels)
        return;
    Sub &s = sub(face, level);
    if (!s.written)
        return;
    s.written = false;
    s.dirty = true;
    any_dirty = true;
}

namespace
{
// A block format's texels as they are.
bgfx::TextureFormat::Enum bc_format(D3DFORMAT format)
{
    return static_cast<bgfx::TextureFormat::Enum>(texture::d3d_format(static_cast<uint32_t>(format)).format);
}
} // namespace

void TexStore::create_gpu()
{
    const FormatInfo info = format_info(format);
    uint64_t flags = 0;
    // bgfx's render-target field is a sample count (RT 1, RT_MSAA_X2 2, RT_MSAA_X4 4), not a set of bits: RT or'ed
    // into an MSAA count names another count (RT | RT_MSAA_X2 is RT_MSAA_X4).
    const uint64_t render_target_flags = (target_flags & BGFX_TEXTURE_RT_MSAA_MASK) ? 0 : BGFX_TEXTURE_RT;
    if (depth_stencil)
    {
        gpu_format = render::DepthStencilFormat();
        flags |= render_target_flags;
    }
    else if (info.block_bytes && !render_target)
    {
        gpu_format = bc_format(format);
        gpu_compressed = true;
    }
    else if (raw_float(format) && !render_target)
        // uploaded as they are (same channel order), in the format texture/core d3d_format names for them
        gpu_format = static_cast<bgfx::TextureFormat::Enum>(texture::d3d_format(static_cast<uint32_t>(format)).format);
    else
    {
        gpu_format = bgfx::TextureFormat::RGBA8;
        if (render_target)
            flags |= render_target_flags;
    }
    flags |= target_flags;
    const bool mips = levels > 1;
    switch (kind)
    {
    case TexKind::Tex2D:
        handle = bgfx::createTexture2D(static_cast<uint16_t>(width), static_cast<uint16_t>(height), mips, 1, gpu_format,
                                       flags);
        break;
    case TexKind::Cube:
        handle = bgfx::createTextureCube(static_cast<uint16_t>(width), mips, 1, gpu_format, flags);
        break;
    case TexKind::Volume:
        handle = bgfx::createTexture3D(static_cast<uint16_t>(width), static_cast<uint16_t>(height),
                                       static_cast<uint16_t>(depth), mips, gpu_format, flags);
        break;
    }
    gpu_failed = !bgfx::isValid(handle);
    if (gpu_failed)
        render::Log().error(
            "texture creation failed: {}x{}x{} levels={} d3dformat={}; drawn with the missing-texture stand-in", width,
            height, depth, levels, static_cast<uint32_t>(format));
    else if (render_target)
        needs_clear = true;
}

namespace
{
texture::Layout layout_of(const TexStore &store)
{
    const bgfx::TextureFormat::Enum bc = bc_format(store.format);
    texture::Layout layout;
    layout.format = bc == bgfx::TextureFormat::BC1   ? texture::DxtFormat::Bc1
                    : bc == bgfx::TextureFormat::BC2 ? texture::DxtFormat::Bc2
                    : bc == bgfx::TextureFormat::BC7 ? texture::DxtFormat::Bc7
                                                     : texture::DxtFormat::Bc3;
    layout.width = store.width;
    layout.height = store.height;
    layout.levels = store.levels;
    layout.faces = store.faces();
    layout.texels = store.material_map ? texture::TexelSpace::Data : texture::TexelSpace::Colour;
    return layout;
}

// bgfx keeps a reference to the shared blob until it has consumed the upload.
const bgfx::Memory *ref_blob(std::shared_ptr<const texture::Blob> blob)
{
    auto *owner = new std::shared_ptr<const texture::Blob>(std::move(blob));
    return bgfx::makeRef((*owner)->data.get(), static_cast<uint32_t>((*owner)->size),
                         [](void *, void *user) { delete static_cast<std::shared_ptr<const texture::Blob> *>(user); },
                         owner);
}

enum class Tier
{
    Direct, // formats other than DXT: uploaded as they are (BC4: bc4_format)
    Bc,     // DXT: BC with the rebuilt mip chain, from the cache or the transcode workers (GPU supports S3TC)
    Etc2,   // DXT: ETC2 with the rebuilt mip chain, from the cache or the transcode workers
    Rgba,   // DXT decoded to RGBA8 here, with the game's own mips (texture_compression=rgba, or a GPU without either)
};

const char *tier_name(Tier tier)
{
    return tier == Tier::Bc ? "bc" : tier == Tier::Etc2 ? "etc2" : "rgba8";
}

// The tier for DXT payloads is fixed per texture kind when the first texture is created:
// it depends only on the GPU capabilities and the `texture_compression` setting, and it is
// logged once. A request the GPU cannot honour is reported as an error, never applied quietly.
Tier resolve_tier(uint16_t need, const char *kind)
{
    const bgfx::Caps *caps = Context::instance().caps();
    const bool bc = (caps->formats[bgfx::TextureFormat::BC1] & need) &&
                    (caps->formats[bgfx::TextureFormat::BC2] & need) &&
                    (caps->formats[bgfx::TextureFormat::BC3] & need);
    const bool etc2 =
        (caps->formats[bgfx::TextureFormat::ETC2] & need) && (caps->formats[bgfx::TextureFormat::ETC2A] & need);
    const Tier best = bc ? Tier::Bc : etc2 ? Tier::Etc2 : Tier::Rgba;
    Tier tier = best;
    const char *requested = "auto";
    switch (texture::Service::instance().mode())
    {
    case texture::Mode::Bc:
        requested = "bc";
        tier = bc ? Tier::Bc : best;
        break;
    case texture::Mode::Etc2:
        requested = "etc2";
        tier = etc2 ? Tier::Etc2 : best;
        break;
    case texture::Mode::Rgba:
        requested = "rgba";
        tier = Tier::Rgba;
        break;
    case texture::Mode::Auto:
        break;
    }
    if (texture::Service::instance().mode() != texture::Mode::Auto && tier == best && tier != Tier::Rgba &&
        strcmp(requested, tier_name(tier)) != 0)
        render::Log().error("texture_compression={} is not supported by this GPU for {} textures; using {}", requested,
                            kind, tier_name(tier));
    if (tier == Tier::Rgba && texture::Service::instance().mode() != texture::Mode::Rgba)
        render::Log().error("this GPU supports neither S3TC nor ETC2 for {} textures: DXT data is decoded to RGBA8 (up "
                            "to 8x the texture memory)",
                            kind);
    if (tier == Tier::Rgba)
        render::Log().info(
            "texture tier rgba8: DXT {} textures keep the game's own mip chains (no rebuilt chains on this tier)",
            kind);
    render::Log().info("texture tier for DXT {} textures: {} (requested {}, S3TC={:d}, ETC2={:d})", kind,
                       tier_name(tier), requested, bc, etc2);
    return tier;
}

Tier tier_2d()
{
    static const Tier tier = resolve_tier(BGFX_CAPS_FORMAT_TEXTURE_2D, "2D");
    return tier;
}

Tier dxt_tier(TexKind kind)
{
    static const Tier tier_cube = resolve_tier(BGFX_CAPS_FORMAT_TEXTURE_CUBE, "cube");
    return kind == TexKind::Cube ? tier_cube : tier_2d();
}

bool is_bc4(D3DFORMAT format)
{
    return static_cast<uint32_t>(format) == texture::dxt_d3d_format(texture::DxtFormat::Bc4);
}

Tier select_tier(const TexStore &store)
{
    if (!format_info(store.format).block_bytes || is_bc4(store.format))
        return Tier::Direct;
    return dxt_tier(store.kind);
}

uint16_t native_caps(TexKind kind)
{
    return kind == TexKind::Cube     ? BGFX_CAPS_FORMAT_TEXTURE_CUBE
           : kind == TexKind::Volume ? BGFX_CAPS_FORMAT_TEXTURE_3D
                                     : BGFX_CAPS_FORMAT_TEXTURE_2D;
}

// BC4 as it is on the bc tier of a GPU that samples it; elsewhere (OpenGL ES 3.0 has no BC4) decoded here to R8, which
// samples the same (r, 0, 0, 1): lossless and only a bimg decode, where EAC R11 would re-encode the blocks. Logged once
// per kind.
bgfx::TextureFormat::Enum bc4_format(const TexStore &store)
{
    const bool native = dxt_tier(store.kind) == Tier::Bc &&
                        (Context::instance().caps()->formats[bgfx::TextureFormat::BC4] & native_caps(store.kind));
    static bool reported[3] = {};
    if (render::Once(reported[static_cast<int>(store.kind)]))
        render::Log().info("texture format BC4 (D3DFORMAT ATI1) for {} textures: {}",
                           store.kind == TexKind::Cube     ? "cube"
                           : store.kind == TexKind::Volume ? "3D"
                                                           : "2D",
                           native ? "native" : "decoded to R8");
    return native ? bgfx::TextureFormat::BC4 : bgfx::TextureFormat::R8;
}

// The bgfx format of a sampled texture's D3D texels as they are (texture/core d3d_format). Its support on this GPU
// is logged once per format and kind: native, converted to RGBA8 by bgfx at upload (emulated), or missing (an error).
bgfx::TextureFormat::Enum texel_format(const TexStore &store)
{
    const auto format =
        static_cast<bgfx::TextureFormat::Enum>(texture::d3d_format(static_cast<uint32_t>(store.format)).format);
    const uint16_t native = native_caps(store.kind);
    const uint16_t emulated = store.kind == TexKind::Cube     ? BGFX_CAPS_FORMAT_TEXTURE_CUBE_EMULATED
                              : store.kind == TexKind::Volume ? BGFX_CAPS_FORMAT_TEXTURE_3D_EMULATED
                                                              : BGFX_CAPS_FORMAT_TEXTURE_2D_EMULATED;
    static bool reported[bgfx::TextureFormat::Count][3] = {};
    bool &done = reported[format][static_cast<int>(store.kind)];
    if (render::Once(done))
    {
        const uint16_t caps = Context::instance().caps()->formats[format];
        const char *kind = store.kind == TexKind::Cube ? "cube" : store.kind == TexKind::Volume ? "3D" : "2D";
        if (caps & native)
            render::Log().info("texture format {} (D3DFORMAT {}) for {} textures: native",
                               bimg::getName(bimg::TextureFormat::Enum(format)), static_cast<uint32_t>(store.format),
                               kind);
        else if (caps & emulated)
            render::Log().info("texture format {} (D3DFORMAT {}) for {} textures: not supported by this GPU, bgfx "
                               "converts it to RGBA8 at upload (twice the memory of 16-bit formats)",
                               bimg::getName(bimg::TextureFormat::Enum(format)), static_cast<uint32_t>(store.format),
                               kind);
        else
            render::Log().error("texture format {} (D3DFORMAT {}) for {} textures is neither supported nor emulated: "
                                "such textures fail to create",
                                bimg::getName(bimg::TextureFormat::Enum(format)), static_cast<uint32_t>(store.format),
                                kind);
    }
    return format;
}

// One level of the CPU copy as the GPU takes it in `gpu_format`: the texels as they are, the unused bits of the X
// formats set (texture::set_opaque), or blocks decoded: DXT to RGBA8 (the Rgba tier), BC4 to R8 (bc4_format).
// `out`: level_upload_size() bytes.
bool decoded(const TexStore &store, bgfx::TextureFormat::Enum gpu_format)
{
    return format_info(store.format).block_bytes &&
           (gpu_format == bgfx::TextureFormat::RGBA8 || gpu_format == bgfx::TextureFormat::R8);
}

size_t level_upload_size(const TexStore &store, bgfx::TextureFormat::Enum gpu_format, uint32_t level)
{
    const uint32_t w = store.level_width(level), h = store.level_height(level);
    const size_t slice = decoded(store, gpu_format)
                             ? static_cast<size_t>(w) * h * (gpu_format == bgfx::TextureFormat::R8 ? 1 : 4)
                             : level_size(store.format, w, h);
    return slice * store.level_depth(level);
}

void write_level(const TexStore &store, const TexStore::Sub &sub, bgfx::TextureFormat::Enum gpu_format, uint32_t level,
                 uint8_t *out)
{
    const size_t bytes = level_upload_size(store, gpu_format, level);
    if (sub.data.empty())
    {
        memset(out, 0, bytes);
        return;
    }
    const uint32_t w = store.level_width(level), h = store.level_height(level), d = store.level_depth(level);
    if (decoded(store, gpu_format))
    {
        const size_t slice_bytes = level_size(store.format, w, h), texels = static_cast<size_t>(w) * h;
        std::vector<uint8_t> rgba(gpu_format == bgfx::TextureFormat::R8 ? texels * 4 : 0);
        for (uint32_t z = 0; z < d; ++z)
        {
            if (rgba.empty())
            {
                texture::decode_rgba8(static_cast<uint32_t>(store.format), sub.data.data() + z * slice_bytes, w, h,
                                      out + z * texels * 4);
                continue;
            }
            texture::decode_rgba8(static_cast<uint32_t>(store.format), sub.data.data() + z * slice_bytes, w, h,
                                  rgba.data());
            for (size_t i = 0; i < texels; ++i)
                out[z * texels + i] = rgba[i * 4];
        }
        return;
    }
    memcpy(out, sub.data.data(), bytes);
    const texture::D3dFormat texels = texture::d3d_format(static_cast<uint32_t>(store.format));
    if (texels.opaque)
        texture::set_opaque(texels.format, out, static_cast<size_t>(w) * h * d);
}

// bgfx can only restrict the mip range of a texture created from an image container;
// D3D textures with a partial mip chain (very common in .tx files) need that. bimg writes the DDS header; the levels
// are written once, straight into the memory bgfx takes (face-major, level-minor, as DDS lays them out): a texture's
// first draw on the game thread pays one pass over its texels (realize_budget.hpp).
// `first_level` drops the largest levels (temporary textures while transcoding).
const bgfx::Memory *make_dds(const TexStore &store, bgfx::TextureFormat::Enum gpu_format, uint32_t first_level = 0)
{
    size_t total = 0;
    for (uint32_t level = first_level; level < store.levels; ++level)
        total += level_upload_size(store, gpu_format, level);
    total *= store.faces();
    bimg::ImageContainer image{};
    image.m_format = static_cast<bimg::TextureFormat::Enum>(gpu_format);
    image.m_offset = UINT32_MAX;
    image.m_data = nullptr; // the header only (bimg::imageGetRawData finds no levels)
    image.m_width = store.level_width(first_level);
    image.m_height = store.level_height(first_level);
    image.m_depth = store.kind == TexKind::Volume ? store.level_depth(first_level) : 0; // DDS: 0 unless a volume
    image.m_numLayers = 1;
    image.m_numMips = static_cast<uint8_t>(store.levels - first_level);
    image.m_cubeMap = store.kind == TexKind::Cube;
    bx::Error error;
    bx::SizerWriter sizer;
    const int32_t header = bimg::imageWriteDds(&sizer, image, nullptr, 0, &error);
    const bgfx::Memory *memory = bgfx::alloc(static_cast<uint32_t>(header + total));
    bx::StaticMemoryBlockWriter writer(memory->data, static_cast<uint32_t>(header));
    bimg::imageWriteDds(&writer, image, nullptr, 0, &error);
    if (!error.isOk())
        trap("DDS container of a texture could not be written (bimg::imageWriteDds)");
    uint8_t *out = memory->data + header;
    for (uint32_t face = 0; face < store.faces(); ++face)
        for (uint32_t level = first_level; level < store.levels; ++level)
        {
            write_level(store, store.subs[face * store.levels + level], gpu_format, level, out);
            out += level_upload_size(store, gpu_format, level);
        }
    return memory;
}

// The texels of every level of every face, none when one is missing.
std::vector<std::span<const uint8_t>> level_bytes(const TexStore &store)
{
    std::vector<std::span<const uint8_t>> levels;
    for (const TexStore::Sub &sub : store.subs)
    {
        if (sub.data.empty())
            return {};
        levels.emplace_back(sub.data);
    }
    return levels;
}

// `now`: the caller completes the job at once (Service::complete_now), whatever the queue holds.
void submit_transcode(TexStore &store, bool bc, bool now = false)
{
    texture::Service &service = texture::Service::instance();
    store.promoted = false;
    if (store.source)
    {
        store.transcode_job = service.submit(layout_of(store), store.transcode_key, bc, store.source);
        return;
    }
    if (!now && !service.has_room())
        return;
    for (const TexStore::Sub &sub : store.subs)
        if (sub.data.empty())
        {
            trap("transcode requested without the texture's DXT data");
            return;
        }
    std::vector<uint8_t> input;
    size_t total = 0;
    for (const TexStore::Sub &sub : store.subs)
        total += sub.data.size();
    input.reserve(total);
    for (const TexStore::Sub &sub : store.subs)
        input.insert(input.end(), sub.data.begin(), sub.data.end());
    store.transcode_job = service.submit(layout_of(store), store.transcode_key, bc, std::move(input), now);
}

bgfx::TextureFormat::Enum bgfx_format(texture::GpuFormat format)
{
    switch (format)
    {
    case texture::GpuFormat::Etc2Rgb8:
        return bgfx::TextureFormat::ETC2;
    case texture::GpuFormat::Etc2Rgba8:
        return bgfx::TextureFormat::ETC2A;
    case texture::GpuFormat::Bc1:
        return bgfx::TextureFormat::BC1;
    case texture::GpuFormat::Bc2:
        return bgfx::TextureFormat::BC2;
    case texture::GpuFormat::Bc3:
        return bgfx::TextureFormat::BC3;
    }
    return bgfx::TextureFormat::Unknown;
}
} // namespace

std::optional<texture::GpuFormat> compressed_2d_format(bool alpha)
{
    const Tier tier = tier_2d();
    if (tier == Tier::Bc)
        return alpha ? texture::GpuFormat::Bc3 : texture::GpuFormat::Bc1;
    if (tier == Tier::Etc2)
        return alpha ? texture::GpuFormat::Etc2Rgba8 : texture::GpuFormat::Etc2Rgb8;
    return std::nullopt;
}

// DXT payloads are never patched in place by the game, and file textures are marked immutable by
// the renderer, so their CPU copy (the bulk of all texture memory) is dropped once the GPU texture
// exists and no transcode job still needs it.
void TexStore::release_shadow()
{
    if ((!format_info(format).block_bytes && !immutable) || render_target ||
        (fallback_bytes && !transcode_job && !source))
        return;
    drop_levels();
}

void TexStore::drop_levels()
{
    if (lookahead)
        lookahead->settle();
    for (Sub &s : subs)
    {
        perf_resize(&render::PerfCounters::texture_shadow_bytes, s.data.size(), 0);
        std::vector<uint8_t>().swap(s.data);
    }
    shadow_released = true;
}

bool TexStore::restore_levels()
{
    if (!shadow_released)
        return true;
    if (!source)
        return false;
    const std::vector<uint8_t> payload = source->read();
    if (payload.empty())
        return false;
    size_t at = 0;
    for (uint32_t face = 0; face < faces(); ++face)
        for (uint32_t level = 0; level < levels; ++level)
        {
            Sub &s = sub(face, level);
            const size_t size = level_size(format, level_width(level), level_height(level));
            perf_resize(&render::PerfCounters::texture_shadow_bytes, s.data.size(), size);
            s.data.assign(payload.begin() + at, payload.begin() + at + size);
            at += size;
        }
    shadow_released = false;
    return true;
}

uint64_t TexStore::gpu_bytes(uint32_t cut_levels) const
{
    const bool rebuilt = format_info(format).block_bytes && !is_bc4(format); // the chain down to 1x1
    const uint32_t count = rebuilt ? texture::full_mip_levels(width, height) : levels;
    uint64_t total = 0;
    for (uint32_t level = cut_levels; level < count; ++level)
        total += level_size(format, level_width(level), level_height(level));
    return total * faces();
}

uint32_t TexStore::max_cut() const
{
    constexpr uint32_t kSmallest = 256; // the side below which nothing is cut: such textures weigh next to nothing
    if (kind != TexKind::Tex2D || render_target || depth_stencil || system_memory || raw_float(format) ||
        contents_gone())
        return 0;
    uint32_t most = 0;
    while (most + 1 < levels && std::max(level_width(most + 1), level_height(most + 1)) >= kSmallest)
        ++most;
    return most;
}

void TexStore::set_cut(uint32_t cut_levels)
{
    // What was uploaded is all there is of a texture whose contents are gone: it keeps its cut (a place loaded after
    // the one that cut it finds it alive).
    if (cut == cut_levels || contents_gone())
        return;
    cut = cut_levels;
    if (!bgfx::isValid(handle))
        return;
    destroy_sampled();
    any_dirty = true; // made again by the next sync
}

void TexStore::create_sampled()
{
    const Tier tier = select_tier(*this);
    if ((tier == Tier::Bc || tier == Tier::Etc2) && create_transcoded(tier == Tier::Bc))
    {
        for (Sub &s : subs)
            s.dirty = false;
        any_dirty = false;
        release_shadow();
        return;
    }
    if (!restore_levels())
    {
        gpu_failed = true; // logged; drawn with the missing-texture stand-in
        any_dirty = false;
        return;
    }
    gpu_format = is_bc4(format)                     ? bc4_format(*this)
                 : !format_info(format).block_bytes ? texel_format(*this)
                 : tier != Tier::Rgba               ? bc_format(format)
                                                    : bgfx::TextureFormat::RGBA8;
    gpu_compressed = bimg::isCompressed(static_cast<bimg::TextureFormat::Enum>(gpu_format));
    handle = bgfx::createTexture(counted_texture_upload(make_dds(*this, gpu_format, cut)));
    gpu_failed = !bgfx::isValid(handle);
    if (gpu_failed)
        render::Log().error(
            "texture creation failed: {}x{} levels={} d3dformat={}; drawn with the missing-texture stand-in", width,
            height, levels, static_cast<uint32_t>(format));
    // a decoded DXT texture cannot take partial DXT updates: re-locking recreates it
    transcoded = tier == Tier::Rgba;
    for (Sub &s : subs)
        s.dirty = false;
    any_dirty = false;
    if (bgfx::isValid(handle))
        release_shadow();
}

void TexStore::look_ahead()
{
    if (!Context::instance().initialised() || system_memory || render_target || depth_stencil || bgfx::isValid(handle))
        return;
    const Tier tier = select_tier(*this);
    if (tier != Tier::Bc && tier != Tier::Etc2)
        return;
    if (auto levels = level_bytes(*this); !levels.empty())
        lookahead = texture::Service::instance().look_ahead(layout_of(*this), tier == Tier::Bc, std::move(levels),
                                                            source != nullptr);
}

uint64_t PlaceTextureBudget()
{
    static const uint64_t budget = texture::place_texture_budget(storm::platform::system::DeviceMemoryBytes());
    return budget;
}

void NoteLoaded(const TexStorePtr &store)
{
    // More than one model's textures; a place's together are over a gigabyte.
    constexpr uint64_t kMaxHeldLevels = 128ull << 20;
    static std::weak_ptr<TexStore> latest;
    static std::deque<std::weak_ptr<TexStore>> held;
    if (const TexStorePtr before = latest.lock(); before && !before->shadow_released)
    {
        before->look_ahead();
        if (before->source)
            held.push_back(before);
    }
    latest = store;
    while (!held.empty() && perf().texture_shadow_bytes > kMaxHeldLevels)
    {
        if (const TexStorePtr oldest = held.front().lock(); oldest && !oldest->shadow_released)
        {
            if (oldest->lookahead)
                oldest->lookahead->finish();
            oldest->drop_levels();
        }
        held.pop_front();
    }
}

bool TexStore::create_transcoded(bool bc)
{
    texture::Service &service = texture::Service::instance();
    const texture::Layout layout = layout_of(*this);
    std::optional<texture::Blob> blob;
    if (source && lookahead)
        lookahead->finish();
    if (source && lookahead && lookahead->state == texture::Lookahead::Done && lookahead->layout == layout &&
        lookahead->bc == bc)
    {
        transcode_key = lookahead->key;
        blob = service.lookup(transcode_key, layout);
    }
    else
    {
        if (!restore_levels())
            return false;
        const std::vector<std::span<const uint8_t>> payload = level_bytes(*this);
        if (payload.empty())
            return false;
        blob = service.lookup(layout, bc, payload, lookahead, transcode_key);
    }
    if (blob)
    {
        if (cut)
            blob = texture::cut_ktx(*blob, cut);
        const uint32_t internal_format = blob->data[28] | blob->data[29] << 8;
        handle = bgfx::createTexture(
            counted_texture_upload(ref_blob(std::make_shared<const texture::Blob>(std::move(*blob)))));
        gpu_format =
            internal_format == 0x9274 ? bgfx::TextureFormat::ETC2
            : internal_format == 0x9278
                ? bgfx::TextureFormat::ETC2A
                : bgfx_format(texture::choose_gpu_format(layout_of(*this).format, nullptr, 0, true)); // the BC tier's
        gpu_compressed = true;
        transcoded = bgfx::isValid(handle);
        full_chain = transcoded;
        return transcoded;
    }
    // Miss: show the game's levels now and swap in the transcoded texture once a worker has made it. On the ETC2
    // tier without S3TC bgfx decodes the interim DXT to RGBA8: its top level is left out when large.
    gpu_compressed = true;
    gpu_format = bc_format(format);
    const bool bc_native = Context::instance().caps()->formats[gpu_format] &
                           (kind == TexKind::Cube ? BGFX_CAPS_FORMAT_TEXTURE_CUBE : BGFX_CAPS_FORMAT_TEXTURE_2D);
    if (!restore_levels())
        return false;
    uint32_t first_level = std::max(cut, !bc_native && levels > 1 && std::max(width, height) >= 1024 ? 1u : 0u);
    const auto interim_bytes = [&](uint32_t from) {
        int64_t bytes = 0;
        for (uint32_t level = from; level < levels; ++level)
            bytes += bc_native ? level_size(format, level_width(level), level_height(level))
                               : int64_t(level_width(level)) * level_height(level) * 4;
        return bytes * faces();
    };
    // Decoded, they are four to eight times what the place's budget counts: together they keep to half of it.
    while (!bc_native && first_level + 1 < levels &&
           service.fallback_bytes() + interim_bytes(first_level) > int64_t(PlaceTextureBudget() / 2))
        ++first_level;
    handle = bgfx::createTexture(counted_texture_upload(make_dds(*this, gpu_format, first_level)));
    if (!bgfx::isValid(handle))
        return false;
    transcoded = true;
    fallback_bytes = interim_bytes(first_level);
    service.add_fallback_bytes(fallback_bytes);
    submit_transcode(*this, bc);
    return true;
}

// The interim (DXT decoded, top level dropped when large) texture becomes final: reported, never silent.
void TexStore::keep_interim(const char *reason)
{
    trap(reason);
    texture::Service &service = texture::Service::instance();
    service.release(transcode_job);
    service.add_fallback_bytes(-fallback_bytes);
    fallback_bytes = 0;
}

void TexStore::finish_transcode()
{
    if (!fallback_bytes)
        return;
    texture::Service &service = texture::Service::instance();
    if (!transcode_job)
    {
        // The queue was full at creation, or a job failed: (re)submit while the DXT data is still here.
        if (contents_gone())
        {
            keep_interim("transcode cannot be retried: the DXT data was already released");
            return;
        }
        submit_transcode(*this, select_tier(*this) == Tier::Bc);
        release_shadow(); // only once a job holds a copy of the data
        return;
    }
    const int state = transcode_job->state.load(std::memory_order_acquire);
    if (state == texture::Job::Failed)
    {
        if (transcode_job->lost)
        {
            keep_interim("transcode failed: the texture's file cannot be read again; it keeps its interim copy");
            return;
        }
        service.release(transcode_job);
        if (source)
            return; // resubmitted on the next call
        if (shadow_released)
            keep_interim("transcode failed and the DXT data is gone; the texture keeps its interim copy");
        return; // otherwise resubmitted on the next call
    }
    if (state != texture::Job::Done)
        return;
    std::shared_ptr<const texture::Blob> result = service.result(*transcode_job);
    if (!result)
    {
        service.release(transcode_job); // its cache file is gone: made again
        return;
    }
    if (cut)
        result = std::make_shared<const texture::Blob>(texture::cut_ktx(*result, cut));
    const bgfx::TextureHandle made = bgfx::createTexture(counted_texture_upload(ref_blob(std::move(result))));
    const bgfx::TextureFormat::Enum made_format = bgfx_format(transcode_job->format);
    if (!bgfx::isValid(made))
    {
        keep_interim("creating the transcoded texture failed; the texture keeps its interim copy");
        return;
    }
    service.release(transcode_job);
    texture_fades().retire(handle); // a draw on screen fades from the interim copy (texture_fade.hpp)
    handle = made;
    gpu_format = made_format;
    full_chain = true;
    texture::Service::instance().add_fallback_bytes(-fallback_bytes);
    fallback_bytes = 0;
}

// For holders of the bgfx handle outside the shim (UI game pictures): the handle must not change
// afterwards, so a pending transcode is completed here instead of being swapped in later. The job runs on
// this thread if no worker has taken it (Service::complete_now): it does not wait behind a scene's queue.
void TexStore::settle()
{
    if (!transcoded || !fallback_bytes)
        return;
    if (!transcode_job)
    {
        if (contents_gone())
        {
            keep_interim("transcode of a pinned texture cannot be retried: the DXT data was already released");
            return;
        }
        submit_transcode(*this, select_tier(*this) == Tier::Bc, true);
        if (!transcode_job)
        {
            keep_interim("transcode of a pinned texture could not be submitted; it keeps its interim copy");
            return;
        }
        release_shadow();
    }
    texture::Service::instance().complete_now(transcode_job);
    finish_transcode();
    if (fallback_bytes)
        keep_interim("transcode of a pinned texture failed; it keeps its interim copy");
}

void TexStore::destroy_sampled()
{
    texture::Service::instance().release(transcode_job);
    texture::Service::instance().add_fallback_bytes(-fallback_bytes);
    fallback_bytes = 0;
    transcoded = false;
    full_chain = false;
    shadow_released = shadow_released && source; // else filled again by its owner
    fade.reset();                                // made again from new contents: nothing to fade from
    if (bgfx::isValid(handle))
        bgfx::destroy(handle);
    handle = BGFX_INVALID_HANDLE;
}

bool TexStore::sync_within_budget(bool budgeted, bool preparing)
{
    if (budgeted && !preparing && transcode_job && !std::exchange(promoted, true))
        texture::Service::instance().promote(transcode_job); // on screen: before the place's other transcodes
    const bool pending = realize_pending();
    if (!pending && !any_dirty)
    {
        sync(); // nothing to copy or upload: not timed
        return true;
    }
    RealizeBudget &budget = realize_budget();
    budgeted = budgeted && pending;
    if (budgeted && !budget.admit(preparing))
    {
        if (bgfx::isValid(handle))
        {
            budget.postponed(); // a finished transcode: its interim copy draws until a later frame swaps it in
            return true;
        }
        budget.left_out();
        return false;
    }
    const auto start = std::chrono::steady_clock::now();
    const uint64_t uploaded = perf().texture_upload_bytes;
    sync();
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    perf().shim_realize_ms += ms;
    if (budgeted)
        budget.made(ms, perf().texture_upload_bytes - uploaded);
    return true;
}

bool TexStore::realize_pending() const
{
    if (system_memory || render_target || depth_stencil || raw_float(format))
        return false;
    if (transcoded) // re-locked contents are made again at once: a postponed one would draw stale
        return !any_dirty && fallback_bytes && transcode_job &&
               transcode_job->state.load(std::memory_order_acquire) == texture::Job::Done;
    return !bgfx::isValid(handle) && !gpu_failed;
}

void TexStore::sync()
{
    if (system_memory)
        return;
    // Float textures (bone palettes, the sea's field) skip the DDS/transcode path: created empty, levels uploaded raw.
    const bool sampled = !render_target && !depth_stencil && !raw_float(format);
    if (transcoded)
    {
        if (!any_dirty)
        {
            finish_transcode();
            return;
        }
        destroy_sampled(); // re-locked: start over from the new contents
    }
    if (!bgfx::isValid(handle))
    {
        if (sampled)
        {
            create_sampled();
            return;
        }
        create_gpu();
        if (!bgfx::isValid(handle))
            return;
    }
    if (!any_dirty || render_target || depth_stencil)
    {
        any_dirty = false;
        return;
    }
    any_dirty = false;
    for (uint32_t face = 0; face < faces(); ++face)
        for (uint32_t level = 0; level < levels; ++level)
        {
            Sub &s = sub(face, level);
            if (!s.dirty || s.data.empty())
                continue;
            s.dirty = false;
            const uint32_t w = level_width(level), h = level_height(level), d = level_depth(level);
            const bgfx::Memory *memory =
                bgfx::alloc(static_cast<uint32_t>(level_upload_size(*this, gpu_format, level)));
            write_level(*this, s, gpu_format, level, memory->data);
            counted_texture_upload(memory);
            switch (kind)
            {
            case TexKind::Tex2D:
                bgfx::updateTexture2D(handle, 0, static_cast<uint8_t>(level), 0, 0, static_cast<uint16_t>(w),
                                      static_cast<uint16_t>(h), memory);
                break;
            case TexKind::Cube:
                bgfx::updateTextureCube(handle, 0, static_cast<uint8_t>(face), static_cast<uint8_t>(level), 0, 0,
                                        static_cast<uint16_t>(w), static_cast<uint16_t>(h), memory);
                break;
            case TexKind::Volume:
                bgfx::updateTexture3D(handle, static_cast<uint8_t>(level), 0, 0, 0, static_cast<uint16_t>(w),
                                      static_cast<uint16_t>(h), static_cast<uint16_t>(d), memory);
                break;
            }
        }
}

namespace
{
const TexStorePtr *store_ptr_of(BaseTexture *texture)
{
    if (!texture)
        return nullptr;
    switch (texture->GetType())
    {
    case D3DRTYPE_TEXTURE:
        return &static_cast<Texture2D *>(texture)->store;
    case D3DRTYPE_CUBETEXTURE:
        return &static_cast<CubeTexture *>(texture)->store;
    case D3DRTYPE_VOLUMETEXTURE:
        return &static_cast<VolumeTexture *>(texture)->store;
    default:
        return nullptr;
    }
}
} // namespace

TexStore *store_of(BaseTexture *texture)
{
    const TexStorePtr *store = store_ptr_of(texture);
    return store ? store->get() : nullptr;
}

TexStorePtr shared_store_of(BaseTexture *texture)
{
    const TexStorePtr *store = store_ptr_of(texture);
    return store ? *store : nullptr;
}

// ---------------------------------------------------------------------------
// surfaces and textures
namespace
{
void fill_desc(const TexStore &store, uint32_t level, D3DSURFACE_DESC *desc)
{
    *desc = {};
    desc->Format = store.format;
    desc->Type = D3DRTYPE_SURFACE;
    desc->Usage = store.usage;
    desc->Pool = store.pool;
    desc->Width = store.addressed_width(level);
    desc->Height = store.addressed_height(level);
}

HRESULT lock_rect(TexStore &store, uint32_t face, uint32_t level, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags)
{
    if (!locked)
        return D3DERR_INVALIDCALL;
    uint32_t pitch = 0;
    uint8_t *data = store.lock(face, level, &pitch, nullptr, (flags & D3DLOCK_READONLY) != 0);
    if (!data)
        return D3DERR_INVALIDCALL;
    locked->Pitch = static_cast<INT>(pitch);
    if (rect)
    {
        const FormatInfo info = format_info(store.format);
        if (info.block_bytes)
            data += static_cast<size_t>(rect->top / 4) * pitch + static_cast<size_t>(rect->left / 4) * info.block_bytes;
        else
            data += static_cast<size_t>(rect->top) * pitch + static_cast<size_t>(rect->left) * info.bytes_per_pixel;
    }
    locked->pBits = data;
    return D3D_OK;
}
} // namespace

HRESULT Surface::GetDesc(D3DSURFACE_DESC *desc)
{
    fill_desc(*store, level, desc);
    return D3D_OK;
}
HRESULT Surface::LockRect(D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags)
{
    return lock_rect(*store, face, level, locked, rect, flags);
}
HRESULT Surface::UnlockRect()
{
    store->unlock(face, level);
    return D3D_OK;
}

HRESULT Texture2D::GetLevelDesc(UINT level, D3DSURFACE_DESC *desc)
{
    if (level >= store->levels)
        return D3DERR_INVALIDCALL;
    fill_desc(*store, level, desc);
    return D3D_OK;
}
HRESULT Texture2D::GetSurfaceLevel(UINT level, Surface **surface)
{
    if (level >= store->levels)
        return D3DERR_INVALIDCALL;
    *surface = new Surface(store, 0, level);
    return D3D_OK;
}
HRESULT Texture2D::LockRect(UINT level, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags)
{
    return lock_rect(*store, 0, level, locked, rect, flags);
}
HRESULT Texture2D::UnlockRect(UINT level)
{
    store->unlock(0, level);
    return D3D_OK;
}

HRESULT CubeTexture::GetLevelDesc(UINT level, D3DSURFACE_DESC *desc)
{
    if (level >= store->levels)
        return D3DERR_INVALIDCALL;
    fill_desc(*store, level, desc);
    return D3D_OK;
}
HRESULT CubeTexture::GetCubeMapSurface(D3DCUBEMAP_FACES face, UINT level, Surface **surface)
{
    if (level >= store->levels || static_cast<uint32_t>(face) >= 6)
        return D3DERR_INVALIDCALL;
    *surface = new Surface(store, static_cast<uint32_t>(face), level);
    return D3D_OK;
}
HRESULT CubeTexture::LockRect(D3DCUBEMAP_FACES face, UINT level, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags)
{
    return lock_rect(*store, static_cast<uint32_t>(face), level, locked, rect, flags);
}
HRESULT CubeTexture::UnlockRect(D3DCUBEMAP_FACES face, UINT level)
{
    store->unlock(static_cast<uint32_t>(face), level);
    return D3D_OK;
}

HRESULT VolumeTexture::GetLevelDesc(UINT level, D3DVOLUME_DESC *desc)
{
    if (level >= store->levels)
        return D3DERR_INVALIDCALL;
    *desc = {};
    desc->Format = store->format;
    desc->Type = D3DRTYPE_VOLUME;
    desc->Usage = store->usage;
    desc->Pool = store->pool;
    desc->Width = store->level_width(level);
    desc->Height = store->level_height(level);
    desc->Depth = store->level_depth(level);
    return D3D_OK;
}
HRESULT VolumeTexture::LockBox(UINT level, D3DLOCKED_BOX *locked, const D3DBOX *box, DWORD flags)
{
    uint32_t pitch = 0, slice = 0;
    uint8_t *data = store->lock(0, level, &pitch, &slice, (flags & D3DLOCK_READONLY) != 0);
    if (!data || !locked)
        return D3DERR_INVALIDCALL;
    locked->RowPitch = static_cast<INT>(pitch);
    locked->SlicePitch = static_cast<INT>(slice);
    if (box)
        data += static_cast<size_t>(box->Front) * slice + static_cast<size_t>(box->Top) * pitch +
                static_cast<size_t>(box->Left) * format_info(store->format).bytes_per_pixel;
    locked->pBits = data;
    return D3D_OK;
}
HRESULT VolumeTexture::UnlockBox(UINT level)
{
    store->unlock(0, level);
    return D3D_OK;
}

// ---------------------------------------------------------------------------
// buffers
void BufferBase::mark(uint32_t offset, uint32_t size)
{
    dirty_begin = std::min(dirty_begin, offset);
    dirty_end = std::max(dirty_end, offset + size);
    ++write_serial;
}

VertexBuffer::~VertexBuffer()
{
    if (device && Context::instance().initialised()) // the device is gone once the context is shut down
        device->forget_transient(this);
    if (bgfx::isValid(handle) && Context::instance().initialised())
        bgfx::destroy(handle);
    perf_resize(&render::PerfCounters::buffer_shadow_bytes, shadow.size(), 0);
    perf_resize(&render::PerfCounters::buffer_gpu_bytes, gpu_bytes, 0);
}
HRESULT VertexBuffer::Lock(UINT offset, UINT size, void **data, DWORD flags)
{
    if (!data || offset > shadow.size())
        return D3DERR_INVALIDCALL;
    if (size == 0 || offset + size > shadow.size())
        size = static_cast<UINT>(shadow.size()) - offset;
    *data = shadow.data() + offset;
    ++lock_count;
    if (!(flags & D3DLOCK_READONLY))
        mark(offset, size);
    return D3D_OK;
}
HRESULT VertexBuffer::Unlock()
{
    if (lock_count)
        --lock_count;
    return D3D_OK;
}
HRESULT VertexBuffer::GetDesc(D3DVERTEXBUFFER_DESC *desc)
{
    *desc = {};
    desc->Format = D3DFMT_VERTEXDATA;
    desc->Type = D3DRTYPE_VERTEXBUFFER;
    desc->Usage = usage;
    desc->Pool = D3DPOOL_MANAGED;
    desc->Size = static_cast<UINT>(shadow.size());
    desc->FVF = fvf;
    return D3D_OK;
}

IndexBuffer::~IndexBuffer()
{
    if (bgfx::isValid(handle) && Context::instance().initialised())
        bgfx::destroy(handle);
    perf_resize(&render::PerfCounters::buffer_shadow_bytes, shadow.size(), 0);
    perf_resize(&render::PerfCounters::buffer_gpu_bytes, gpu_bytes, 0);
}
HRESULT IndexBuffer::Lock(UINT offset, UINT size, void **data, DWORD flags)
{
    if (!data || offset > shadow.size())
        return D3DERR_INVALIDCALL;
    if (size == 0 || offset + size > shadow.size())
        size = static_cast<UINT>(shadow.size()) - offset;
    *data = shadow.data() + offset;
    ++lock_count;
    if (!(flags & D3DLOCK_READONLY))
        mark(offset, size);
    return D3D_OK;
}
HRESULT IndexBuffer::Unlock()
{
    if (lock_count)
        --lock_count;
    return D3D_OK;
}
HRESULT IndexBuffer::GetDesc(D3DINDEXBUFFER_DESC *desc)
{
    *desc = {};
    desc->Format = index32 ? D3DFMT_INDEX32 : D3DFMT_INDEX16;
    desc->Type = D3DRTYPE_INDEXBUFFER;
    desc->Usage = usage;
    desc->Pool = D3DPOOL_MANAGED;
    desc->Size = static_cast<UINT>(shadow.size());
    return D3D_OK;
}

} // namespace storm::shim
