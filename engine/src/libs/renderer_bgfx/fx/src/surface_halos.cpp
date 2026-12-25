#include "storm/fx/surface_halos.hpp"

#include "gpu_util.hpp"
#include "storm/render/log.hpp"

#include <algorithm>
#include <cmath>

namespace storm::fx
{
using namespace detail;

namespace
{
struct QuadVertex
{
    float x, y, z;
    float u, v, w;
};

const bgfx::VertexLayout &Layout()
{
    static const bgfx::VertexLayout layout = [] {
        bgfx::VertexLayout l;
        l.begin()
            .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord0, 3, bgfx::AttribType::Float)
            .end();
        return l;
    }();
    static_assert(sizeof(QuadVertex) == 6 * sizeof(float));
    return layout;
}

constexpr uint16_t kLeastTile = 16, kMostTile = 64;
// The rows of a target count up with clip y where its origin is at the bottom, else down (gl_FragCoord).
float RowSign()
{
    return bgfx::getCaps()->originBottomLeft ? 1.0f : -1.0f;
}
} // namespace

SurfaceHalos::~SurfaceHalos()
{
    Shutdown();
}

bool SurfaceHalos::Prepare(int &budget)
{
    if (!bgfx::isValid(u_clip_))
    {
        u_clip_ = bgfx::createUniform("u_surfaceClip", bgfx::UniformType::Mat4);
        u_surface_ = bgfx::createUniform("u_surfaceHalo", bgfx::UniformType::Vec4, 2);
        u_blur_ = bgfx::createUniform("u_surfaceBlur", bgfx::UniformType::Vec4, 2);
        s_emission_ = bgfx::createUniform("s_fxSurfaceEmission", bgfx::UniformType::Sampler);
        s_depth_ = bgfx::createUniform("s_fxSceneDepth", bgfx::UniformType::Sampler);
        s_shining_ = bgfx::createUniform("s_fxShining", bgfx::UniformType::Sampler);
        s_blurred_ = bgfx::createUniform("s_fxShiningBlurred", bgfx::UniformType::Sampler);
    }
    const struct
    {
        bgfx::ProgramHandle &program;
        const char *vertex, *fragment;
    } programs[] = {{copy_, "vs_fx_surface_halo", "fs_fx_surface_halo"},
                    {blur_, "vs_fx_halo", "fs_fx_surface_halo_blur"},
                    {glow_, "vs_fx_halo", "fs_fx_surface_halo_glow"}};
    for (const auto &p : programs)
    {
        if (bgfx::isValid(p.program))
            continue;
        if (budget <= 0)
            return false;
        p.program = LoadProgram(p.vertex, p.fragment);
        --budget;
        if (!bgfx::isValid(p.program))
            return false;
    }
    return true;
}

bgfx::FrameBufferHandle SurfaceHalos::Atlas()
{
    for (bgfx::FrameBufferHandle &target : atlas_)
        if (!bgfx::isValid(target))
            target =
                bgfx::createFrameBuffer(kAtlasWidth, kAtlasHeight, LightFormat(), BGFX_TEXTURE_RT | kClampLinear);
    return atlas_[0];
}

bool SurfaceHalos::Place(const Lamp &lamp, const Scene &scene)
{
    if (!bgfx::isValid(glow_))
        return false;
    const std::optional<HaloRegion> region = SurfaceHaloRegion(lamp.surface, lamp.clip, lamp.size, lamp.scale);
    if (!region)
        return false;
    // Two texels a pixel of the scene until the tile is as large as it may be: a small far lamp does not twinkle.
    const auto side = [](float span, uint16_t pixels) {
        return static_cast<uint16_t>(std::clamp(std::ceil(span * static_cast<float>(pixels)),
                                                static_cast<float>(kLeastTile), static_cast<float>(kMostTile)));
    };
    const uint16_t w = side(region->hi.x - region->lo.x, scene.width),
                   h = side(region->hi.y - region->lo.y, scene.height);
    if (next_x_ + w > kAtlasWidth)
        next_x_ = 0, row_y_ = static_cast<uint16_t>(row_y_ + row_height_), row_height_ = 0;
    if (row_y_ + h > kAtlasHeight)
    {
        if (render::Once(full_logged_))
            render::Log().warn("fx: halos: the atlas of shining lamps is full with {} of them: the others of the frame "
                               "have no glow",
                               placed_.size());
        return false;
    }
    placed_.push_back({lamp, scene, *region, {next_x_, row_y_, w, h}});
    next_x_ = static_cast<uint16_t>(next_x_ + w);
    row_height_ = std::max(row_height_, h);
    return true;
}

void SurfaceHalos::Copy(bgfx::ViewId view, bgfx::TextureHandle emission, uint32_t emission_flags, uint64_t primitive)
{
    const Placed &p = placed_.back();
    const HaloRegion &r = p.region;
    // The region of the scene's clip space onto the tile's: clip x and y scaled and moved, depth and w as they are.
    const float sign = RowSign();
    const glm::vec2 atlas(kAtlasWidth, kAtlasHeight), texel(p.tile[0], p.tile[1]), size(p.tile[2], p.tile[3]);
    const glm::vec2 scale = size / atlas * 2.0f / (r.hi - r.lo);
    glm::vec2 low = texel / atlas * 2.0f - 1.0f; // the tile's clip corner where the region's lies
    if (sign < 0.0f)
        low.y = 1.0f - (texel.y + size.y) / atlas.y * 2.0f;
    const glm::vec2 move = low - r.lo * scale;
    std::array<float, 16> clip = p.lamp.clip;
    for (int i = 0; i < 4; ++i)
        for (int c = 0; c < 2; ++c)
            clip[i * 4 + c] = clip[i * 4 + c] * scale[c] + clip[i * 4 + 3] * move[c];
    bgfx::setUniform(u_clip_, clip.data());
    // The scene's pixel under a texel of the atlas.
    const glm::vec2 pixels(p.scene.width, p.scene.height);
    const glm::vec2 step = (r.hi - r.lo) * 0.5f * pixels / size;
    glm::vec2 first = (r.lo * 0.5f + 0.5f) * pixels;
    if (sign < 0.0f)
        first.y = (0.5f - r.hi.y * 0.5f) * pixels.y;
    const glm::vec2 offset = first - texel * step;
    // A pixel's width at the lamp is no difference of depth: its own frame does not hide a far lamp's glass.
    const float slack = p.lamp.depth_scale * 2.0f / (pixels.y * p.lamp.scale[1]);
    const float halo[2][4] = {{step.x, step.y, offset.x, offset.y},
                              {pixels.x, pixels.y, slack, p.lamp.strength}};
    bgfx::setUniform(u_surface_, halo, 2);
    bgfx::setTexture(0, s_emission_, emission, emission_flags);
    bgfx::setTexture(1, s_depth_, p.scene.depth, kClampPoint);
    const uint16_t top = sign < 0.0f ? p.tile[1] : static_cast<uint16_t>(kAtlasHeight - p.tile[1] - p.tile[3]);
    bgfx::setScissor(p.tile[0], top, p.tile[2], p.tile[3]);
    bgfx::setStencil(BGFX_STENCIL_NONE);
    bgfx::setState(BGFX_STATE_WRITE_RGB | primitive | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_ONE) |
                   BGFX_STATE_BLEND_EQUATION(BGFX_STATE_BLEND_EQUATION_MAX));
    bgfx::submit(view, copy_);
}

// A quad over the clip rectangle xy..zw whose coordinates run over the rectangle xy..zw of `coordinates`.
bool SurfaceHalos::Quad(const glm::vec4 &clip, const glm::vec4 &coordinates)
{
    if (bgfx::getAvailTransientVertexBuffer(4, Layout()) < 4)
    {
        if (unbuffered_++ % 600 == 0)
            render::Log().error("fx: halos: no transient vertex buffer: a lamp's glow not drawn ({} times so far)",
                                unbuffered_);
        return false;
    }
    bgfx::TransientVertexBuffer buffer;
    bgfx::allocTransientVertexBuffer(&buffer, 4, Layout());
    auto *v = reinterpret_cast<QuadVertex *>(buffer.data);
    for (int i = 0; i < 4; ++i)
    {
        const bool right = i & 1, up = i & 2;
        v[i] = {right ? clip.z : clip.x,
                up ? clip.w : clip.y,
                0.0f,
                right ? coordinates.z : coordinates.x,
                up ? coordinates.w : coordinates.y,
                1.0f};
    }
    bgfx::setVertexBuffer(0, &buffer);
    return true;
}

void SurfaceHalos::Blur(bgfx::ViewId &view)
{
    const float sign = RowSign();
    const glm::vec2 atlas(kAtlasWidth, kAtlasHeight);
    for (int axis = 0; axis < 2; ++axis, ++view)
    {
        SetupView(view, axis == 0 ? "fx lamp glows blur x" : "fx lamp glows blur y", atlas_[1 + axis], kAtlasWidth,
                  kAtlasHeight, true);
        for (const Placed &p : placed_)
        {
            const glm::vec2 lo(p.tile[0], p.tile[1]), size(p.tile[2], p.tile[3]), hi = lo + size;
            const glm::vec2 deviation = p.region.deviation / (p.region.hi - p.region.lo) * size;
            const glm::vec2 a = lo / atlas, b = hi / atlas;
            const glm::vec4 clip(a.x * 2.0f - 1.0f, sign * (a.y * 2.0f - 1.0f), b.x * 2.0f - 1.0f,
                                 sign * (b.y * 2.0f - 1.0f));
            if (!Quad(clip, {a.x, a.y, b.x, b.y}))
                return;
            // At least that wide in texels, or a glow narrower than one would flicker as it moves between them.
            const float wide = std::max(deviation[axis], 0.65f), core = std::max(deviation[axis] * 0.35f, 0.65f);
            const float blur[2][4] = {
                {axis == 0 ? 1.0f / atlas.x : 0.0f, axis == 1 ? 1.0f / atlas.y : 0.0f, 0.5f / (core * core),
                 0.5f / (wide * wide)},
                {(lo.x + 0.5f) / atlas.x, (lo.y + 0.5f) / atlas.y, (hi.x - 0.5f) / atlas.x, (hi.y - 0.5f) / atlas.y}};
            bgfx::setUniform(u_blur_, blur, 2);
            bgfx::setTexture(0, s_shining_, bgfx::getTexture(atlas_[axis]), kClampLinear);
            bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_PT_TRISTRIP);
            bgfx::submit(view, blur_);
        }
    }
}

void SurfaceHalos::Draw(bgfx::ViewId view)
{
    const float sign = RowSign();
    const glm::vec2 atlas(kAtlasWidth, kAtlasHeight);
    for (const Placed &p : placed_)
    {
        const HaloRegion &r = p.region;
        const glm::vec2 lo(p.tile[0], p.tile[1]), hi = lo + glm::vec2(p.tile[2], p.tile[3]);
        // The clip rectangle's bottom is the tile's first row where rows count upwards, else its last.
        const float bottom = (sign > 0.0f ? lo.y : hi.y) / atlas.y, top = (sign > 0.0f ? hi.y : lo.y) / atlas.y;
        if (!Quad({r.lo.x, r.lo.y, r.hi.x, r.hi.y}, {lo.x / atlas.x, bottom, hi.x / atlas.x, top}))
            return;
        const float halo[2][4] = {{p.lamp.color[0], p.lamp.color[1], p.lamp.color[2], 0.0f},
                                  {(lo.x + 0.5f) / atlas.x, (lo.y + 0.5f) / atlas.y, (hi.x - 0.5f) / atlas.x,
                                   (hi.y - 0.5f) / atlas.y}};
        bgfx::setUniform(u_surface_, halo, 2);
        bgfx::setTexture(0, s_shining_, bgfx::getTexture(atlas_[0]), kClampLinear);
        bgfx::setTexture(1, s_blurred_, bgfx::getTexture(atlas_[2]), kClampLinear);
        // A screen, as Halos lays its own.
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_PT_TRISTRIP |
                       BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_COLOR));
        bgfx::submit(view, glow_);
    }
}

void SurfaceHalos::Forget()
{
    placed_.clear();
    next_x_ = row_y_ = row_height_ = 0;
}

void SurfaceHalos::Shutdown()
{
    Forget();
    for (bgfx::FrameBufferHandle &target : atlas_)
        Destroy(target);
    for (bgfx::ProgramHandle *program : {&copy_, &blur_, &glow_})
        Destroy(*program);
    for (bgfx::UniformHandle *u : {&u_clip_, &u_surface_, &u_blur_, &s_emission_, &s_depth_, &s_shining_, &s_blurred_})
        Destroy(*u);
}

} // namespace storm::fx
