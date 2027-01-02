#include "storm/fx/shadows.hpp"

#include "gpu_util.hpp"
#include "storm/render/log.hpp"

#include <bx/math.h>

#include <algorithm>

namespace storm::fx
{
using namespace detail;

Shadows::~Shadows()
{
    Shutdown();
}

void Shadows::Shutdown()
{
    DestroyTargets();
    Destroy(map_);
    Destroy(caster_);
    Destroy(s_map_);
    Destroy(u_params_);
    map_size_ = 0;
    static_valid_ = false;
    dynamic_dirty_ = true;
}

void Shadows::DestroyTargets()
{
    for (bgfx::FrameBufferHandle &target : still_target_)
        Destroy(target);
    for (bgfx::FrameBufferHandle &target : far_target_)
        Destroy(target);
    Destroy(dynamic_target_);
}

void Shadows::EnsureResources(int map_size, bool far_layer, bool pair)
{
    if (!bgfx::isValid(s_map_))
    {
        s_map_ = bgfx::createUniform("s_fxShadowMap", bgfx::UniformType::Sampler);
        u_params_ = bgfx::createUniform("u_fxShadow", bgfx::UniformType::Vec4, kParams);
    }
    if (map_size_ == map_size && map_far_ == far_layer && map_pair_ == pair && bgfx::isValid(map_))
        return;
    DestroyTargets();
    Destroy(map_);
    // The layers (shadows.hpp): still slot 0, dynamic, [far 0], [still slot 1, [far 1]].
    const int still_1 = far_layer ? 3 : 2;
    const int layers = 2 + (far_layer ? 1 : 0) + (pair ? (far_layer ? 2 : 1) : 0);
    // Linear filtering on a compare sampler is the hardware 2x2 percentage-closer filter.
    map_ = bgfx::createTexture2D(static_cast<uint16_t>(map_size), static_cast<uint16_t>(map_size), false,
                                 static_cast<uint16_t>(layers), bgfx::TextureFormat::D16,
                                 BGFX_TEXTURE_RT | BGFX_SAMPLER_COMPARE_LEQUAL | kClampLinear);
    // A framebuffer per layer: drawing one neither loads nor stores the others.
    // (No resolve flags: Attachment::init's default asks for mips, which a depth attachment cannot have.)
    const auto target = [this](int layer) {
        bgfx::Attachment attachment;
        attachment.init(map_, bgfx::Access::Write, static_cast<uint16_t>(layer), 1, 0, BGFX_ATTACHMENT_NONE);
        return bgfx::createFrameBuffer(1, &attachment, false);
    };
    still_target_[0] = target(0);
    dynamic_target_ = target(1);
    if (far_layer)
        far_target_[0] = target(2);
    if (pair)
    {
        still_target_[1] = target(still_1);
        if (far_layer)
            far_target_[1] = target(4);
    }
    bool made = bgfx::isValid(still_target_[0]) && bgfx::isValid(dynamic_target_);
    for (int slot = 0; slot < (pair ? 2 : 1); ++slot)
        made = made && bgfx::isValid(still_target_[slot]) && (!far_layer || bgfx::isValid(far_target_[slot]));
    if (!made)
        render::Log().error(
            "fx: Shadows: the sun map's layers could not be made render targets (D16 array, {} x {} x {}): no sun "
            "shadows",
            map_size, map_size, layers);
    map_size_ = map_size;
    map_far_ = far_layer;
    map_pair_ = pair;
    static_valid_ = false;
    dynamic_dirty_ = true;
}

bgfx::ProgramHandle Shadows::CasterProgram()
{
    if (!bgfx::isValid(caster_))
        caster_ = LoadProgram("vs_fx_shadow_caster", "fs_fx_shadow_caster");
    return caster_;
}

bool Shadows::Begin(const Settings &settings, const SunFrame &frame)
{
    const SunShadowBudget budget = SunShadowBudgetFor(settings.shadows);
    const int size = budget.size;
    active_ = false;
    static_wanted_ = false;
    dynamic_casters_ = 0;
    params_ = {}; // strength 0: receivers are fully lit
    if (size == 0)
        return false;
    if (!SupportsShadowMap())
    {
        if (render::Once(reported_bind_))
            render::Log().error(
                "fx: Shadows::Begin(): no D16 array depth render target on this device (Support::shadow_map)");
        return false;
    }
    const SunLayers &layers = frame.layers;
    const bool far_layer = layers.far_half > 0.0f;
    EnsureResources(size, far_layer, layers.pair);
    if (frame.strength <= 0.0f || layers.size != size || !bgfx::isValid(still_target_[0]) ||
        !bgfx::isValid(dynamic_target_) || (far_layer && !bgfx::isValid(far_target_[0])) ||
        (layers.pair && !bgfx::isValid(still_target_[1])))
        return false;
    active_ = true;
    static_wanted_ = frame.still_slot >= 0 || !static_valid_;
    const int slot = std::max(frame.still_slot, 0);
    static_tent_ = frame.tent_edges || budget.still_tent;

    const bgfx::Caps *caps = bgfx::getCaps();
    const std::array<float, 16> view = layers.View(frame.origin);
    // The model's projections map depth to 0..1; GL clip space wants -1..1.
    const auto clip = [caps](std::array<float, 16> projection) {
        if (caps->homogeneousDepth)
            for (int row = 0; row < 4; ++row)
                projection[row * 4 + 2] = projection[row * 4 + 2] * 2.0f - projection[row * 4 + 3];
        return projection;
    };
    const uint16_t side = static_cast<uint16_t>(size);
    // Default view mode: bgfx groups the depth-only draws by program.
    if (static_wanted_)
    {
        bgfx::setViewName(frame.static_view, "fx sun map, still geometry");
        bgfx::setViewMode(frame.static_view, bgfx::ViewMode::Default);
        bgfx::setViewFrameBuffer(frame.static_view, still_target_[slot]);
        bgfx::setViewRect(frame.static_view, 0, 0, side, side);
        bgfx::setViewClear(frame.static_view, BGFX_CLEAR_DEPTH, 0, 1.0f, 0);
        bgfx::setViewTransform(frame.static_view, view.data(), clip(layers.StillProjection(slot)).data());
        bgfx::touch(frame.static_view);
        if (far_layer)
        {
            bgfx::setViewName(frame.far_view, "fx sun map, still geometry far");
            bgfx::setViewMode(frame.far_view, bgfx::ViewMode::Default);
            bgfx::setViewFrameBuffer(frame.far_view, far_target_[slot]);
            bgfx::setViewRect(frame.far_view, 0, 0, side, side);
            bgfx::setViewClear(frame.far_view, BGFX_CLEAR_DEPTH, 0, 1.0f, 0);
            bgfx::setViewTransform(frame.far_view, view.data(), clip(layers.FarProjection(slot)).data());
            bgfx::touch(frame.far_view);
        }
        static_valid_ = true;
    }
    dynamic_view_ = frame.dynamic_view;
    bgfx::setViewName(dynamic_view_, "fx sun map, moving casters");
    bgfx::setViewMode(dynamic_view_, bgfx::ViewMode::Default);
    bgfx::setViewFrameBuffer(dynamic_view_, dynamic_target_);
    bgfx::setViewRect(dynamic_view_, 0, 0, side, side);
    bgfx::setViewClear(dynamic_view_, BGFX_CLEAR_DEPTH, 0, 1.0f, 0);
    bgfx::setViewTransform(dynamic_view_, view.data(), clip(layers.DynamicProjection()).data());

    // Receivers: callers' world -> light clip -> uv and 0..1 depth, unslanted (fx_sun_map.sh slants per layer);
    // Bind() puts the camera's view space in front.
    float world_to_clip[16];
    bx::mtxMul(world_to_clip, view.data(), layers.StaticProjection().data());
    const float flip = caps->originBottomLeft ? 0.5f : -0.5f;
    const float bias[16] = {0.5f, 0.0f, 0.0f, 0.0f, 0.0f, flip, 0.0f, 0.0f,
                            0.0f, 0.0f, 1.0f, 0.0f, 0.5f, 0.5f, 0.0f, 1.0f};
    bx::mtxMul(world_to_shadow_.data(), world_to_clip, bias);
    camera_view_ = {}; // recomputed by the next Bind()
    const float depth_range = layers.far_plane - layers.near_plane;
    const glm::vec3 k = layers.DynamicFromStatic(); // top-left origin
    const float dynamic_v = caps->originBottomLeft ? 1.0f - k[0] - k[2] : k[2];
    const float v_sign = caps->originBottomLeft ? -1.0f : 1.0f;
    const glm::vec2 slant_0 = layers.UvSlant(layers.Slant(layers.still_sun[0])),
                    slant_1 = layers.UvSlant(layers.Slant(layers.still_sun[1]));
    params_[0] = {1.0f / static_cast<float>(size), frame.strength, 1.5f * layers.static_texel,
                  1.5f * layers.static_texel / depth_range};
    params_[1] = {k[0], k[1], dynamic_v, 1.5f * layers.dynamic_texel / depth_range};
    params_[2] = {1.5f * layers.dynamic_texel, 0.0f, 0.0f, -4.0f * depth_range}; // facing: 1 from 14° to the sun on
    params_[3] = {0.0f, layers.pair ? layers.blend : 0.0f, 0.0f, 0.0f};
    params_[4] = {slant_0[0], slant_0[1] * v_sign, slant_1[0], slant_1[1] * v_sign};
    far_scale_ = layers.FarFromStatic();
    return true;
}

void Shadows::End()
{
    if (!active_)
        return;
    active_ = false;
    if (dynamic_casters_ > 0)
        dynamic_dirty_ = true; // its draws run the view, with its clear
    else if (dynamic_dirty_)
    {
        bgfx::touch(dynamic_view_); // once: back to "open"
        dynamic_dirty_ = false;
    }
}

bool Shadows::BindUnshadowed(const Settings &settings)
{
    const int size = SunShadowBudgetFor(settings.shadows).size;
    if (size == 0 || !SupportsShadowMap())
    {
        if (render::Once(reported_bind_))
            render::Log().error("fx: Shadows::BindUnshadowed(): no shadow map for these settings");
        return false;
    }
    EnsureResources(size, map_far_, map_pair_);
    static const std::array<std::array<float, 4>, kParams> unshadowed{
        {{}, {}, {}, {}, {}, {1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}}};
    bgfx::setUniform(u_params_, unshadowed.data(), kParams);
    bgfx::setTexture(kShadowMapStage, s_map_, map_);
    return true;
}

void Shadows::Bind(const std::array<float, 16> &camera_view, const SunReceiver &receiver)
{
    if (!bgfx::isValid(map_))
    {
        if (render::Once(reported_bind_))
            render::Log().error("fx: Shadows::Bind() before Shadows::Begin(): no shadow map exists");
        return;
    }
    if (camera_view != camera_view_)
    {
        float inverse_view[16];
        bx::mtxInverse(inverse_view, camera_view.data());
        bx::mtxMul(view_to_shadow_.data(), inverse_view, world_to_shadow_.data());
        camera_view_ = camera_view;
    }
    std::array<std::array<float, 4>, kParams> params = params_;
    params[2][1] = static_casters_ ? (static_tent_ ? 2.0f : 1.0f) : 0.0f; // fx_sun_map.sh: the still layers' filter
    params[2][2] = receiver.dynamic_reaches ? 1.0f : 0.0f;
    params[3] = {receiver.shade, params_[3][1], receiver.ground ? 1.0f : 0.0f, receiver.far_layer ? far_scale_ : 0.0f};
    for (size_t row = 0; row < 3; ++row) // the matrix's rows: a vec4 a row instead of a mat4's four
        params[5 + row] = {view_to_shadow_[row], view_to_shadow_[4 + row], view_to_shadow_[8 + row],
                           view_to_shadow_[12 + row]};
    bgfx::setUniform(u_params_, params.data(), kParams);
    bgfx::setTexture(kShadowMapStage, s_map_, map_);
}

} // namespace storm::fx
