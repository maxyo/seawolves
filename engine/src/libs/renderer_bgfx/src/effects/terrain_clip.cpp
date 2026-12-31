#include "terrain_clip.hpp"

#include "../shim/device.hpp"
#include "../shim/shim.hpp"
#include "effects/layer_arrays.hpp"
#include "storm/render/effects.hpp"
#include "storm/render/frame_owner.hpp"
#include "storm/render/log.hpp"

#include <bx/math.h>

#include <cmath>

namespace storm::effects
{

bool TerrainClip::create()
{
    const bgfx::Caps *caps = shim::Context::instance().caps();
    constexpr uint16_t kFramebuffer = BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER;
    if (!caps || !(caps->formats[bgfx::TextureFormat::RGBA8] & kFramebuffer) ||
        !(caps->formats[bgfx::TextureFormat::D16] & kFramebuffer) || caps->limits.maxTextureLayers < kLayers ||
        caps->limits.maxFBAttachments < kLayers)
    {
        unsupported_ = true;
        render::Log().error("effects: the device renders into no three RGBA8 array layers: no ground clip, the objects "
                            "that blend into the ground keep their own feet");
        return false;
    }
    texture_ = bgfx::createTexture2D(kSize, kSize, false, kLayers, bgfx::TextureFormat::RGBA8,
                                     BGFX_TEXTURE_RT | BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP);
    depth_ = bgfx::createTexture2D(kSize, kSize, false, 1, bgfx::TextureFormat::D16, BGFX_TEXTURE_RT_WRITE_ONLY);
    bgfx::Attachment attachments[kLayers + 1];
    for (uint16_t layer = 0; layer < kLayers; ++layer)
        attachments[layer].init(texture_, bgfx::Access::Write, layer, 1, 0, BGFX_ATTACHMENT_NONE);
    attachments[kLayers].init(depth_, bgfx::Access::Write, 0, 1, 0, BGFX_ATTACHMENT_NONE); // a depth makes no mips
    frame_buffer_ = bgfx::createFrameBuffer(kLayers + 1, attachments, false);
    u_clip_ = bgfx::createUniform("u_fxClip", bgfx::UniformType::Vec4, 6);
    u_painted_ = bgfx::createUniform("u_fxClipPainted", bgfx::UniformType::Vec4);
    u_to_volume_ = bgfx::createUniform("u_fxClipToVolume", bgfx::UniformType::Mat4);
    s_tex0_ = bgfx::createUniform("s_tex0", bgfx::UniformType::Sampler);
    s_mask_ = bgfx::createUniform("s_clipMask", bgfx::UniformType::Sampler);
    s_layer_albedo_ = bgfx::createUniform("s_clipLayerAlbedo", bgfx::UniformType::Sampler);
    s_layer_material_ = bgfx::createUniform("s_clipLayerMaterial", bgfx::UniformType::Sampler);
    s_material_ = bgfx::createUniform("s_clipMaterial", bgfx::UniformType::Sampler);
    s_stage1_ = bgfx::createUniform("s_clipStage1", bgfx::UniformType::Sampler);
    const bgfx::Memory *texels = bgfx::alloc(3 * 4);
    std::fill(texels->data, texels->data + texels->size, uint8_t(0));
    empty_layers_ = bgfx::createTexture2D(1, 1, false, 3, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_NONE, texels);
    return bgfx::isValid(frame_buffer_);
}

void TerrainClip::prepare(shim::Device &device, ShadowCasters &volumes, const glm::vec3 &camera, uint32_t frame)
{
    if (prepared_frame_ == frame)
        return;
    prepared_frame_ = frame;
    volume_.reset();
    if (reported_bake_ != baked_frame_ && baked_)
    {
        reported_bake_ = baked_frame_;
        render::Log().info("effects: ground clip baked around ({:.0f}, {:.0f}): {} ground draws",
                           bound_.origin_x + 0.5f * kSide, bound_.origin_z + 0.5f * kSide, baked_draws_);
    }
    // Only while something that blends was drawn since the last frame's prepare, and the camera left the clip's middle.
    const bool wanted = wanted_;
    wanted_ = false;
    if (!wanted)
        return;
    const glm::vec2 centre{bound_.origin_x + 0.5f * kSide, bound_.origin_z + 0.5f * kSide};
    const float lift = camera.y - bound_.base;
    if (baked_ &&
        glm::all(glm::lessThanEqual(glm::abs(glm::vec2(camera.x, camera.z) - centre), glm::vec2(0.25f * kSide))) &&
        lift >= 0.25f * kRange && lift <= 0.75f * kRange)
        return;
    if (unsupported_ || (!bgfx::isValid(texture_) && !create()))
        return;
    // A view of its own before the scene's (a game view opened at the frame's first caster would follow the scene view
    // that reads the clip, and cut it): the one free view id before the game's.
    constexpr bgfx::ViewId view = render::kPreGameViewBegin + 7;
    bgfx::setViewName(view, "fx terrain clip");
    bgfx::setViewMode(view, bgfx::ViewMode::Sequential);
    bgfx::setViewTransform(view, nullptr, nullptr);
    // On whole texels of the world, so a still ground keeps its texels from one bake to the next.
    constexpr float kTexel = kSide / kSize;
    Bound next;
    next.texture = texture_;
    next.origin_x = std::floor((camera.x - 0.5f * kSide) / kTexel) * kTexel;
    next.origin_z = std::floor((camera.z - 0.5f * kSide) / kTexel) * kTexel;
    next.base = camera.y - 0.5f * kRange;
    const bgfx::Caps *caps = shim::Context::instance().caps();
    next.rows_against_z = !caps->originBottomLeft;
    bgfx::setViewFrameBuffer(view, frame_buffer_);
    bgfx::setViewRect(view, 0, 0, kSize, kSize);
    bgfx::setViewClear(view, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0, 1.0f, 0); // 0: no ground
    // From above: the view's x is the world's x, its y the world's z; the clip's space starts at its centre and base.
    const glm::vec3 origin{next.origin_x + 0.5f * kSide, next.base, next.origin_z + 0.5f * kSide};
    std::array<float, 16> look, projection, to_clip;
    bx::mtxLookAt(look.data(), bx::Vec3(0.0f, kRange, 0.0f), bx::Vec3(0.0f, 0.0f, 0.0f), bx::Vec3(0.0f, 0.0f, 1.0f));
    bx::mtxOrtho(projection.data(), -0.5f * kSide, 0.5f * kSide, -0.5f * kSide, 0.5f * kSide, 0.0f, kRange, 0.0f,
                 caps->homogeneousDepth);
    // As every shadow volume: the view's own transform stays the identity, the casters' model matrix ends in the
    // clip's projection; the shaders take the clip's space back from it for the height and the normal.
    bx::mtxMul(to_clip.data(), look.data(), projection.data());
    bx::mtxInverse(to_volume_.data(), to_clip.data());
    ShadowVolume volume;
    volume.view = view;
    volume.origin = origin;
    volume.state = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS;
    volume.transform = to_clip;
    volume.set_clip_bounds(to_clip, caps->homogeneousDepth);
    volume.ground = [this](shim::Device &d, const ShadowCaster &caster) { return draw_ground(d, caster); };
    volume_ = volumes.publish(volume);
    bound_ = next;
    baked_ = true;
    baked_frame_ = frame;
    baked_draws_ = 0;
}

bgfx::ProgramHandle TerrainClip::draw_ground(shim::Device &device, const ShadowCaster &caster)
{
    const render::EffectsSurfaceMaterial &surface = *caster.surface;
    if (surface.painted)
        return draw_painted(device, caster);
    // Caribbean Legend takes a ground's triangles only with their colour texture.
    shim::TexStore *colour = shim::store_of(device.s.textures[0]);
    if (caster.skinned || !caster.normals || caster.texcoords < 1 || !colour || colour->kind != shim::TexKind::Tex2D)
        return BGFX_INVALID_HANDLE;
    const auto ready = [](shim::TexStore *store) {
        if (!store)
            return false;
        store->sync();
        return bgfx::isValid(store->handle);
    };
    if (!ready(colour))
    {
        baked_ = false; // its texture comes in a later frame: baked again then
        return BGFX_INVALID_HANDLE;
    }
    bgfx::setTexture(0, s_tex0_, colour->handle, device.sampler_flags(0, *colour));
    // Every sampler of the program gets a texture of its type, read or not (GL refuses a draw that leaves another type
    // on a unit): the colour stands in for the unused 2D maps, the empty array for the layers'.
    bgfx::setTexture(1, s_mask_, colour->handle);
    bgfx::setTexture(2, s_layer_albedo_, empty_layers_);
    bgfx::setTexture(3, s_layer_material_, empty_layers_);
    bgfx::setTexture(4, s_material_, colour->handle);
    bgfx::setTexture(5, s_stage1_, colour->handle);
    std::array<float, 24> u{};
    u[0] = u[1] = u[2] = u[3] = 1.0f;
    std::copy(surface.albedo_uv.begin(), surface.albedo_uv.end(), u.begin() + 8);
    u[12] = caster.material.cut > 0.0f && caster.material.stage[0] > 0.5f ? caster.material.cut : 0.0f;
    u[13] = surface.roughness;
    u[15] = 1.0f / kRange;
    shim::TexStore *rma = shim::store_of(surface.packed_normal ? surface.normal : surface.rma);
    const bool has_rma = ready(rma);
    u[14] = !has_rma ? 0.0f : surface.packed_normal ? 2.0f : 1.0f;
    if (has_rma)
        bgfx::setTexture(4, s_material_, rma->handle, device.sampler_flags(0, *rma));
    // The ground's stage 1 and vertex occlusion as the material programs take them (Lighting::prepare_pbr).
    shim::TexStore *stage1 =
        surface.occlusion_uv1 && caster.texcoords >= 2 ? shim::store_of(device.s.textures[1]) : nullptr;
    if (stage1 && stage1->kind == shim::TexKind::Tex2D && ready(stage1))
    {
        u[20] = 1.0f;
        bgfx::setTexture(5, s_stage1_, stage1->handle, device.sampler_flags(1, *stage1));
    }
    u[21] = surface.vertex_occlusion && caster.texcoords >= 2 ? 1.0f : 0.0f;
    shim::TexStore *mask = shim::store_of(surface.layer_mask);
    if (surface.layers && caster.texcoords >= 2)
        std::copy(surface.layer_tiling.begin(), surface.layer_tiling.end(), u.begin());
    if (surface.layers && caster.texcoords >= 2 && ready(mask))
    {
        u[7] = 1.0f;
        bgfx::setTexture(1, s_mask_, mask->handle, device.sampler_flags(0, *mask));
        const uint32_t tiling = device.sampler_flags(0, *colour); // the layers tile as the base
        const render::EffectsLayerSet::Array &albedo = surface.layers->array(render::EffectsLayerKind::Albedo);
        const render::EffectsLayerSet::Array &material = surface.layers->array(render::EffectsLayerKind::Rma);
        for (size_t layer = 0; layer < 3; ++layer)
        {
            u[4 + layer] = bgfx::isValid(albedo.handle) && albedo.present[layer] ? 1.0f : 0.0f;
            u[16 + layer] = has_rma && bgfx::isValid(material.handle) && material.present[layer] ? 1.0f : 0.0f;
        }
        bgfx::setTexture(2, s_layer_albedo_, bgfx::isValid(albedo.handle) ? albedo.handle : empty_layers_, tiling);
        bgfx::setTexture(3, s_layer_material_, bgfx::isValid(material.handle) ? material.handle : empty_layers_,
                         tiling);
    }
    bgfx::setUniform(u_clip_, u.data(), 6);
    bgfx::setUniform(u_to_volume_, to_volume_.data());
    ++baked_draws_;
    return device.program(shim::shader_id_by_name("vs_terrain_clip"), shim::shader_id_by_name("fs_terrain_clip"));
}

bgfx::ProgramHandle TerrainClip::draw_painted(shim::Device &device, const ShadowCaster &caster)
{
    const render::EffectsSurfaceMaterial &surface = *caster.surface;
    shim::TexStore *base = shim::store_of(device.s.textures[0]);
    if (!base || !caster.normals)
        return BGFX_INVALID_HANDLE;
    const std::optional<PaintedMaps> maps = MapsOf(*surface.painted);
    if (!maps)
        return BGFX_INVALID_HANDLE;
    shim::TexStore *stage1 = surface.occlusion_uv1 ? shim::store_of(device.s.textures[1]) : nullptr;
    if (stage1)
        stage1->sync();
    if (!maps->ready() || (stage1 && !bgfx::isValid(stage1->handle)))
    {
        baked_ = false; // baked again when they are there
        return BGFX_INVALID_HANDLE;
    }
    painted_.bind(*maps, device.sampler_flags(0, *base)); // as the material programs sample them
    if (stage1)
        bgfx::setTexture(5, s_stage1_, stage1->handle, device.sampler_flags(1, *stage1));
    else
        bgfx::setTexture(5, s_stage1_, shim::Context::instance().missing_texture());
    const float origin[4] = {bound_.origin_x + 0.5f * kSide, bound_.base, bound_.origin_z + 0.5f * kSide,
                             (stage1 ? 1.0f : -1.0f) / kRange};
    bgfx::setUniform(u_painted_, origin);
    bgfx::setUniform(u_to_volume_, to_volume_.data());
    ++baked_draws_;
    return device.program(shim::shader_id_by_name("vs_terrain_clip_painted"),
                          shim::shader_id_by_name("fs_terrain_clip_painted"));
}

void TerrainClip::shutdown()
{
    painted_.shutdown();
    if (bgfx::isValid(frame_buffer_))
        bgfx::destroy(frame_buffer_);
    for (bgfx::TextureHandle *texture : {&texture_, &depth_, &empty_layers_})
        if (bgfx::isValid(*texture))
        {
            bgfx::destroy(*texture);
            *texture = BGFX_INVALID_HANDLE;
        }
    for (bgfx::UniformHandle *u : {&u_clip_, &u_painted_, &u_to_volume_, &s_tex0_, &s_mask_, &s_layer_albedo_,
                                   &s_layer_material_, &s_material_, &s_stage1_})
        if (bgfx::isValid(*u))
        {
            bgfx::destroy(*u);
            *u = BGFX_INVALID_HANDLE;
        }
    frame_buffer_ = BGFX_INVALID_HANDLE;
    bound_ = {};
    baked_ = false;
    unsupported_ = false;
    wanted_ = false;
    prepared_frame_ = UINT32_MAX;
    volume_.reset();
}

} // namespace storm::effects
