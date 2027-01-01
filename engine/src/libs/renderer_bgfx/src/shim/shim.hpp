// D3D9-shaped shim over bgfx: internal declarations.
//
// The engine talks to a D3D9-shaped device (storm_render_types.h);
// the objects behind those interfaces are implemented here on bgfx handles.
// All D3D conventions (row vectors, 0..1 depth, top-left render targets,
// integer pixel centres, BGRA colours, triangle fans) are translated in this
// directory only.
#pragma once

#include "storm_render_types.h"
#include "storm/fx/aggregate_light.hpp"
#include "storm/render/log.hpp"
#include "texture_fade.hpp"
#include "../effects/skin_reference.hpp"

#include <atomic>

#include <bgfx/bgfx.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace storm::texture
{
struct Job;
struct FileSource;
struct Lookahead;
} // namespace storm::texture
namespace storm::fx
{
struct AlphaMask;
struct SkinTone;
struct TexturePixels;
} // namespace storm::fx
namespace storm::effects
{
struct NormalMapEntry;
struct UpscaleEntry;
} // namespace storm::effects

namespace storm::shim
{

// Logs an unimplemented path once per message ("[storm-bgfx] TRAP") and returns D3DERR_INVALIDCALL.
HRESULT trap(const char *what);
// Writes the per-method trap counters collected so far to the log.
void dump_traps();

struct Device;
class Context;

// ---------------------------------------------------------------------------
// formats
struct FormatInfo
{
    uint8_t bytes_per_pixel = 0; // 0 for block formats
    uint8_t block_bytes = 0;     // 8 or 16 for DXTn
    bool depth = false;
};
FormatInfo format_info(D3DFORMAT format);
bool raw_float(D3DFORMAT format);
uint32_t level_pitch(D3DFORMAT format, uint32_t width);
uint32_t level_size(D3DFORMAT format, uint32_t width, uint32_t height);

// ---------------------------------------------------------------------------
// texture storage shared by textures and surfaces
enum class TexKind : uint8_t
{
    Tex2D,
    Cube,
    Volume,
};

struct TexStore
{
    Device *device = nullptr;
    TexKind kind = TexKind::Tex2D;
    uint32_t width = 0, height = 0, depth = 1, levels = 1;
    D3DFORMAT format = D3DFMT_UNKNOWN;
    DWORD usage = 0;
    D3DPOOL pool = D3DPOOL_DEFAULT;
    bool render_target = false;
    // As a render target: the frame (Context::frame_index() + 1) a view last drew into it, and whether it was also
    // drawn into within the eight frames before that one: a target the game renders again and again (draw.cpp).
    uint64_t target_frame = 0;
    bool target_recurring = false;
    bool needs_clear = false; // a render target whose GPU memory was never written (see Device::clear_if_new)
    bool gpu_failed = false;  // bgfx refused its GPU texture (logged): sampled, it draws the missing-texture stand-in
    bool depth_stencil = false;
    bool system_memory = false; // never uploaded (offscreen plain surfaces)
    bool backbuffer = false;    // the game's offscreen backbuffer colour/depth
    // The game picture's 3D scene stores at an internal size (fx render scale): the size the game addresses (its
    // viewports, scissors, GetDesc), the display size. 0 = the store's own size.
    uint32_t game_width = 0, game_height = 0;
    uint64_t target_flags = 0; // extra bgfx texture flags of a render target (MSAA of the scene target)
    bool immutable = false;    // MarkTextureImmutable: no CPU copy is kept after the upload

    bgfx::TextureHandle handle = BGFX_INVALID_HANDLE;
    bgfx::TextureFormat::Enum gpu_format = bgfx::TextureFormat::Unknown;
    bool gpu_compressed = false;

    struct Sub
    {
        std::vector<uint8_t> data; // D3D-format shadow copy; may be released after upload
        bool dirty = false;
        bool written = false; // locked for writing since the last unlock (D3DLOCK_READONLY locks are not)
        uint32_t lock_count = 0;
    };
    std::vector<Sub> subs; // face * levels + level
    bool any_dirty = false;
    uint32_t bound_frame = 0;

    // DXT textures on the BC and ETC2 tiers (texture/core/service.hpp): `handle` is either the transcoded texture
    // with its rebuilt mip chain or, while `transcode_job` runs, an interim one made from the game's levels.
    bool transcoded = false; // the handle is not in `format`; re-locking recreates it
    bool full_chain = false; // the handle holds the rebuilt chain down to 1x1 (texture/core/mips.hpp)
    uint64_t transcode_key = 0;
    std::shared_ptr<texture::Lookahead> lookahead; // its cache file, looked for between the load and the first draw
    // Where its levels are in the game's files (render::SetTextureSource): they are read again when they are needed
    // instead of being kept. Null for a texture made another way.
    std::shared_ptr<const texture::FileSource> source;
    // The largest levels its GPU copy goes without: its place does not fit in the budget
    // (texture/core/place_budget.hpp).
    uint32_t cut = 0;
    int64_t fallback_bytes = 0; // size of the interim texture, 0 once the transcoded one is in place
    std::shared_ptr<texture::Job> transcode_job;
    bool promoted = false; // its job was moved ahead of the queue
    // Effects: the texture's alpha cuts holes into what it covers (foliage, nets, gratings, rigging): its alpha at a
    // small size, made when the game file is loaded (effects/texture_pixels.hpp); null for textures without holes.
    // Every pass that draws a material's depth or coverage cuts by it (effects/casters.hpp).
    std::shared_ptr<const fx::AlphaMask> cutout;
    // Every texel of the game file's levels has alpha 255 (effects/texture_pixels.hpp texture_opaque), or its alpha is
    // no coverage (render::DeclareOcclusionAlpha): an alpha test of it alone cannot fail. A writing lock clears it.
    bool opaque = false;
    // Effects: a character atlas's skin colour, read at its skinned draws (effects/lighting.cpp).
    effects::SkinReference skin;
    // Effects: the colours of an emission map at a small size, kept for the lamps whose glow is measured on it after
    // its CPU copy is gone (render::DeclareEmissionMap); null for others.
    std::shared_ptr<const fx::TexturePixels> emission;
    // Effects: the normal map derived from this height texture (src/effects/normal_maps.hpp), null for others.
    std::shared_ptr<effects::NormalMapEntry> normal_map;
    // Effects: the game file's normalized path (fx::NormalizeTexturePath), for the parallax census; empty for textures
    // the game made itself (render targets, the renderer's own).
    std::string name;
    // Effects: a number no other texture of the process has had (set by make_store): keys the parallax census, which
    // must not mistake a new texture for a freed one at the same address.
    uint64_t serial = 0;
    // A location lightmap (lighting\<time>\...\shadow.tga): the surfaces it lies on carry the sun's shadows already.
    bool lightmap = false;
    // A material's normal or roughness / metal / occlusion map (render::DeclareMaterialMap): its texels are numbers,
    // not colour (texture::TexelSpace::Data).
    bool material_map = false;
    // Effects: the gloss map derived from this colour texture (src/effects/normal_maps.hpp), null for others.
    std::shared_ptr<effects::NormalMapEntry> gloss_map;
    // Effects: its neural ×2 (src/effects/upscale.hpp), drawn in its place near the camera; null without a ×2 target.
    std::shared_ptr<effects::UpscaleEntry> upscale;
    // The handle its draws bound last and the one it fades from after a swap (texture_fade.hpp; Device::draw).
    TextureFade fade;

    ~TexStore();
    uint32_t faces() const
    {
        return kind == TexKind::Cube ? 6 : 1;
    }
    uint32_t level_width(uint32_t level) const
    {
        return std::max(1u, width >> level);
    }
    uint32_t level_height(uint32_t level) const
    {
        return std::max(1u, height >> level);
    }
    uint32_t addressed_width(uint32_t level) const
    {
        return game_width ? game_width : level_width(level);
    }
    uint32_t addressed_height(uint32_t level) const
    {
        return game_height ? game_height : level_height(level);
    }
    uint32_t level_depth(uint32_t level) const
    {
        return kind == TexKind::Volume ? std::max(1u, depth >> level) : 1;
    }
    Sub &sub(uint32_t face, uint32_t level)
    {
        return subs[face * levels + level];
    }
    // A read-only lock (D3DLOCK_READONLY) does not make the level dirty: its unlock uploads nothing.
    uint8_t *lock(uint32_t face, uint32_t level, uint32_t *pitch, uint32_t *slice_pitch, bool read_only);
    void unlock(uint32_t face, uint32_t level);
    // Its levels from its file, when they are not in memory; false when they cannot be read (logged). drop_levels()
    // frees them again.
    bool restore_levels();
    void drop_levels();
    // GPU bytes without the `cut` largest levels.
    uint64_t gpu_bytes(uint32_t cut) const;
    // The most levels it can go without.
    uint32_t max_cut() const;
    // A new cut: its GPU copy is made again. None for a texture that cannot be made again (contents_gone).
    void set_cut(uint32_t levels);
    // Creates the bgfx texture if needed and uploads dirty levels.
    void sync();
    // sync() within the frame's realize budget (realize_budget.hpp; `budgeted`: a 3D scene draw, or the scene being
    // prepared). False: it has no GPU copy and waits for a later frame.
    bool sync_within_budget(bool budgeted, bool preparing);
    // Whether sync() would make a GPU copy of this sampled texture: its first, or the swap of a finished transcode
    // (the in-play realize budget, realize_budget.hpp).
    bool realize_pending() const;
    void create_gpu();
    void release_shadow();
    void settle();
    bool shadow_released = false;
    // Only the GPU copy is left of its texels: nothing in memory, no file to read them from.
    bool contents_gone() const
    {
        return shadow_released && !source;
    }
    // The file's texels are all here and stay as they are: its first draw finds the cache file read, or its key where
    // its levels can be read again.
    void look_ahead();
    void create_sampled();
    void destroy_sampled();
    bool create_transcoded(bool bc);
    void finish_transcode();
    void keep_interim(const char *reason);
};
using TexStorePtr = std::shared_ptr<TexStore>;
// Game thread. A texture's levels are filled. The one before it, declared by now for what it is, is looked up on the
// workers; past kMaxHeldLevels the levels of the oldest that can be read again are dropped.
void NoteLoaded(const TexStorePtr &store);
// The GPU memory a place's textures may take on this device (texture/core/place_budget.hpp).
uint64_t PlaceTextureBudget();
TexStorePtr make_store(Device *device, TexKind kind, uint32_t width, uint32_t height, uint32_t depth, uint32_t levels,
                       DWORD usage, D3DFORMAT format, D3DPOOL pool);

// ---------------------------------------------------------------------------
// objects: reference counted like the D3D9 objects the renderer was written against
struct Object
{
    virtual ~Object() = default;
    ULONG AddRef()
    {
        return ++refs_;
    }
    ULONG Release()
    {
        const ULONG r = --refs_;
        if (r == 0)
            delete this;
        return r;
    }

  private:
    std::atomic<ULONG> refs_{1};
};

struct BaseTexture : Object
{
    virtual D3DRESOURCETYPE GetType() const = 0;
    virtual DWORD GetLevelCount() const = 0;
};

struct Surface final : Object
{
    TexStorePtr store;
    uint32_t face = 0, level = 0;
    Surface(TexStorePtr s, uint32_t f, uint32_t l) : store(std::move(s)), face(f), level(l)
    {
    }
    HRESULT GetDesc(D3DSURFACE_DESC *desc);
    HRESULT LockRect(D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags);
    HRESULT UnlockRect();
    D3DRESOURCETYPE GetType() const
    {
        return D3DRTYPE_SURFACE;
    }
};

struct Texture2D final : BaseTexture
{
    TexStorePtr store;
    explicit Texture2D(TexStorePtr s) : store(std::move(s))
    {
    }
    D3DRESOURCETYPE GetType() const override
    {
        return D3DRTYPE_TEXTURE;
    }
    DWORD GetLevelCount() const override
    {
        return store->levels;
    }
    HRESULT GetLevelDesc(UINT level, D3DSURFACE_DESC *desc);
    HRESULT GetSurfaceLevel(UINT level, Surface **surface);
    HRESULT LockRect(UINT level, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags);
    HRESULT UnlockRect(UINT level);
};

struct CubeTexture final : BaseTexture
{
    TexStorePtr store;
    explicit CubeTexture(TexStorePtr s) : store(std::move(s))
    {
    }
    D3DRESOURCETYPE GetType() const override
    {
        return D3DRTYPE_CUBETEXTURE;
    }
    DWORD GetLevelCount() const override
    {
        return store->levels;
    }
    HRESULT GetLevelDesc(UINT level, D3DSURFACE_DESC *desc);
    HRESULT GetCubeMapSurface(D3DCUBEMAP_FACES face, UINT level, Surface **surface);
    HRESULT LockRect(D3DCUBEMAP_FACES face, UINT level, D3DLOCKED_RECT *locked, const RECT *rect, DWORD flags);
    HRESULT UnlockRect(D3DCUBEMAP_FACES face, UINT level);
};

struct VolumeTexture final : BaseTexture
{
    TexStorePtr store;
    explicit VolumeTexture(TexStorePtr s) : store(std::move(s))
    {
    }
    D3DRESOURCETYPE GetType() const override
    {
        return D3DRTYPE_VOLUMETEXTURE;
    }
    DWORD GetLevelCount() const override
    {
        return store->levels;
    }
    HRESULT GetLevelDesc(UINT level, D3DVOLUME_DESC *desc);
    HRESULT LockBox(UINT level, D3DLOCKED_BOX *locked, const D3DBOX *box, DWORD flags);
    HRESULT UnlockBox(UINT level);
};

// Returns the storage behind any of the three texture classes (or nullptr).
TexStore *store_of(BaseTexture *texture);
// The same, shared: whoever keeps it past the call (a cache of what a texture covers) keeps the storage alive after the
// game releases the texture, instead of holding a pointer that dangles then.
TexStorePtr shared_store_of(BaseTexture *texture);

// ---------------------------------------------------------------------------
// buffers
struct BufferBase
{
    Device *device = nullptr;
    std::vector<uint8_t> shadow;
    uint32_t dirty_begin = UINT32_MAX, dirty_end = 0; // bytes not yet sent to the GPU copy
    // The bgfx frame (Context::submitted_frames) a draw last read the GPU copy. bgfx applies a frame's buffer updates
    // before all its draws, so bytes written after such a draw go to the frame's later draws as transient copies.
    uint32_t gpu_draw_frame = UINT32_MAX;
    uint32_t write_serial = 0; // incremented by every writing Lock
    size_t gpu_bytes = 0;      // size of the bgfx snapshot (perf accounting)
    uint32_t lock_count = 0;
    DWORD usage = 0;
    void mark(uint32_t offset, uint32_t size);
    [[nodiscard]] bool rewritten_after_draw(uint32_t bgfx_frame) const
    {
        return gpu_draw_frame == bgfx_frame && dirty_begin < dirty_end;
    }
};

struct VertexBuffer final : Object, BufferBase
{
    DWORD fvf = 0;
    // Bounds of vertex ranges drawn from this buffer (Device::draw_bounds), valid for `bounds_serial`: the box's centre
    // and half sizes, and the radius round that centre.
    struct RangeBounds
    {
        uint32_t first, count, stride, offset;
        glm::vec3 center, half;
        float radius;
    };
    std::vector<RangeBounds> bounds;
    uint32_t bounds_serial = UINT32_MAX;
    // The smallest vertex colour alpha of vertex ranges drawn from this buffer (Device::vertex_alpha), valid for
    // `alphas_serial`.
    struct RangeAlpha
    {
        uint32_t first, count, stride, offset;
        uint8_t alpha;
    };
    std::vector<RangeAlpha> alphas;
    uint32_t alphas_serial = UINT32_MAX;
    // GPU copy (Device::upload_buffer): a range of bgfx's shared dynamic buffers in the layout (`stride`) it is drawn
    // with; rewrites update it in place.
    bgfx::DynamicVertexBufferHandle handle = BGFX_INVALID_HANDLE;
    uint32_t stride = 0;
    ~VertexBuffer() override;
    HRESULT Lock(UINT offset, UINT size, void **data, DWORD flags);
    HRESULT Unlock();
    HRESULT GetDesc(D3DVERTEXBUFFER_DESC *desc);
    D3DRESOURCETYPE GetType() const
    {
        return D3DRTYPE_VERTEXBUFFER;
    }
};

struct IndexBuffer final : Object, BufferBase
{
    bool index32 = false;
    bgfx::DynamicIndexBufferHandle handle = BGFX_INVALID_HANDLE; // shared, updated in place (see VertexBuffer)
    ~IndexBuffer() override;
    HRESULT Lock(UINT offset, UINT size, void **data, DWORD flags);
    HRESULT Unlock();
    HRESULT GetDesc(D3DINDEXBUFFER_DESC *desc);
    D3DRESOURCETYPE GetType() const
    {
        return D3DRTYPE_INDEXBUFFER;
    }
};

// ---------------------------------------------------------------------------
// vertex layouts
inline constexpr uint32_t kMaxStreams = 4;
struct LayoutInfo
{
    bgfx::VertexLayout layout[kMaxStreams];
    bgfx::VertexLayoutHandle handle[kMaxStreams] = {BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
                                                    BGFX_INVALID_HANDLE};
    uint16_t stride[kMaxStreams] = {};
    uint16_t extent[kMaxStreams] = {}; // bytes the attributes span, before padding to the stream stride
    uint8_t stream_count = 0;
    bool rhw = false, has_normal = false, has_color0 = false, has_color1 = false;
    bool skinned = false; // XYZB5 | LASTBETA_UBYTE4: blend weights + bone indices (GPU skinning)
    uint8_t texcoord_size[8] = {};
    uint8_t texcoord_count = 0;
};

struct VertexDeclaration final : Object
{
    std::vector<D3DVERTEXELEMENT9> elements; // without the D3DDECL_END terminator
    // One layout per combination of stream strides it is drawn with: a declaration is shared by vertex buffers of
    // different strides (the geometry service's caustic declaration serves every model type), and a bgfx layout
    // carries its stride.
    std::vector<std::unique_ptr<LayoutInfo>> layouts;
};

// ---------------------------------------------------------------------------
// programmable shaders: technique shader keys mapped to hand-ported bgfx shaders (ports.hpp)
struct ShaderPort;
struct VertexShader final : Object
{
    std::vector<DWORD> bytecode;
    const ShaderPort *port = nullptr;
};
struct PixelShader final : Object
{
    std::vector<DWORD> bytecode;
    const ShaderPort *port = nullptr;
};

// ---------------------------------------------------------------------------
// device state
inline constexpr uint32_t kMaxStages = 8;
inline constexpr uint32_t kFfStages = 5;
// One fixed-function texture stage as the fragment programs read it (ff_stages.sh): the D3D operations, the arguments
// as D3DTA selector + 16 complement + 32 alpha replicate, the result to D3DTA_TEMP, projected coordinates (not with
// pre-transformed vertices), a texture bound.
struct FfStageCodes
{
    uint32_t colour_op = 0;
    uint8_t colour_arg1 = 0, colour_arg2 = 0, colour_arg0 = 0;
    uint32_t alpha_op = 0;
    uint8_t alpha_arg1 = 0, alpha_arg2 = 0, alpha_arg0 = 0;
    bool temp = false, projected = false, bound = false;
    bool operator==(const FfStageCodes &) const = default;
};
// A draw's stages up to the first disabled one (Device::ff_stages).
struct FfStages
{
    uint8_t count = 0;
    std::array<FfStageCodes, kFfStages> stage{};
    bool point_sprite = false; // D3DRS_POINTSPRITEENABLE on a point list (the stars)
};
inline constexpr uint32_t kMaxLights = 8;
inline constexpr uint32_t kRenderStateCount = 210;
inline constexpr uint32_t kVsConstants = 96;
inline constexpr uint32_t kPsConstants = 30; // c0..c29: the sea port uses all (ps_2_0 has 32)

struct DeviceState
{
    DWORD rs[kRenderStateCount] = {};
    DWORD tss[kMaxStages][33] = {};
    DWORD sampler[kMaxStages][14] = {};
    D3DMATRIX world{}, view{}, proj{};
    D3DMATRIX texture[kMaxStages] = {};
    D3DMATERIAL9 material{};
    D3DVIEWPORT9 viewport{};
    RECT scissor{};
    float clip_plane[6][4] = {};
    float vs_const[kVsConstants][4] = {};
    float ps_const[kPsConstants][4] = {};
    DWORD fvf = 0;
    // non-owning in the struct; the Device keeps the matching references
    BaseTexture *textures[kMaxStages] = {};
    BaseTexture *vertex_texture = nullptr; // D3DVERTEXTEXTURESAMPLER0: the bone palette of skinned draws
    BaseTexture *shore_texture = nullptr;  // D3DVERTEXTEXTURESAMPLER1: the sea's shore
    VertexBuffer *stream[kMaxStreams] = {};
    UINT stream_offset[kMaxStreams] = {}, stream_stride[kMaxStreams] = {};
    IndexBuffer *indices = nullptr;
    VertexDeclaration *decl = nullptr;
    VertexShader *vs = nullptr;
    PixelShader *ps = nullptr;
};

struct Light
{
    D3DLIGHT9 light{};
    bool enabled = false;
    fx::AggregateRef aggregate;
};

struct StateBlock final : Object
{
    Device *device;
    DeviceState state;
    std::vector<Light> lights;
    explicit StateBlock(Device *d);
    ~StateBlock() override;
    HRESULT Capture();
    HRESULT Apply();
};

struct Direct3D final : Object
{
    HRESULT GetAdapterDisplayMode(UINT adapter, D3DDISPLAYMODE *mode);
    HRESULT GetDeviceCaps(UINT adapter, D3DDEVTYPE type, D3DCAPS9 *caps);
    HRESULT CheckDeviceMultiSampleType(UINT, D3DDEVTYPE, D3DFORMAT, BOOL, D3DMULTISAMPLE_TYPE, DWORD *)
    {
        return D3DERR_NOTAVAILABLE;
    }
    HRESULT CreateDevice(UINT adapter, D3DDEVTYPE type, HWND window, DWORD flags, D3DPRESENT_PARAMETERS *params,
                         Device **device);
};

void fill_caps(D3DCAPS9 *caps);
// The entry point Renderer creates the device through.
Direct3D *CreateDirect3D();

} // namespace storm::shim
