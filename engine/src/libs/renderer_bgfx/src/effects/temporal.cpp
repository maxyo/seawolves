#include "effects/temporal.hpp"

#include "effects/effects.hpp"
#include "shim/device.hpp"
#include "storm/render/motion.hpp"

#include <cstring>

namespace storm::effects
{

namespace
{
fx::RowMatrix Row(const D3DMATRIX &m)
{
    fx::RowMatrix r;
    for (int i = 0; i < 16; ++i)
        r[i] = m.m[i / 4][i % 4];
    return r;
}

constexpr fx::RowMatrix kIdentity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
} // namespace

bool Temporal::prepare(shim::Device &device, int &budget)
{
    return velocity_.Prepare(budget) && device.prepare_velocity_programs(budget);
}

void Temporal::begin_scene_frame(const shim::Device &device)
{
    if (frame_ == presented_)
        return;
    frame_ = presented_;
    camera_view_ = copy_view_ = UINT16_MAX;
    camera_seen_ = false;
    const shim::TexStore &scene = *device.back_color->store;
    width_ = static_cast<uint16_t>(scene.width);
    height_ = static_cast<uint16_t>(scene.height);
    const uint32_t display = device.held_color ? device.held_color->width : scene.width;
    jitter_ = fx::JitterPixels(index_, fx::JitterPhases(scene.width, display));
    const auto &context = shim::Context::instance();
    velocity_.SetFrame(width_, height_, fx::ClipYSign(context.flip_y()), context.caps()->homogeneousDepth, jitter_);
}

std::array<float, 2> Temporal::jitter(const shim::Device &device)
{
    if (!on_ || device.rt != device.back_color || device.scene_done)
        return {0.0f, 0.0f};
    begin_scene_frame(device);
    return jitter_;
}

void Temporal::scene_camera(const glm::mat4 &camera, const D3DMATRIX &proj, const glm::vec3 &origin)
{
    // Every draw of the scene reports it; most frames have one.
    if (camera_seen_ && camera == scene_view_ && memcmp(&proj, scene_proj_.data(), sizeof(scene_proj_)) == 0 &&
        origin == scene_origin_)
        return;
    scene_view_ = camera;
    memcpy(scene_proj_.data(), &proj, sizeof(scene_proj_));
    scene_origin_ = origin;
    for (int i = 0; i < 16; ++i)
        view_[i] = camera[i / 4][i % 4]; // glm's storage is D3D's row order
    proj_ = Row(proj);
    origin_ = glm::dvec3(origin);
    camera_seen_ = true;
}

bool Temporal::camera_view(const D3DMATRIX &view) const
{
    return Row(view) == view_;
}

fx::TemporalUpscale::Input Temporal::upscale_input(bgfx::TextureHandle depth,
                                                   const std::array<float, 16> &projection) const
{
    fx::TemporalUpscale::Input input;
    if (!on_ || !camera_seen_ || frame_ != presented_)
        return input;
    input.velocity = velocity_.Texture();
    input.depth = depth;
    input.jitter = jitter_;
    input.proj00 = projection[0];
    input.proj11 = projection[5];
    input.proj22 = projection[10];
    input.proj32 = projection[14];
    input.delta_seconds =
        previous_camera_ ? std::chrono::duration<float>(scene_time_ - previous_scene_time_).count() : 0.0f;
    input.reset = !previous_camera_;
    return input;
}

bool Temporal::open_views(shim::Device &device)
{
    if (copy_view_ != UINT16_MAX)
        return true;
    const shim::TexStore &depth = *device.back_depth->store;
    const bgfx::FrameBufferHandle target = velocity_.CopyTarget(depth.handle, depth.serial, width_, height_);
    if (!bgfx::isValid(target))
        return false;
    const uint16_t texture = velocity_.Texture().idx;
    camera_view_ = device.after_scene_view("fx velocity camera", texture);
    copy_view_ = device.after_scene_view("fx velocity", texture);
    if (camera_view_ == UINT16_MAX || copy_view_ == UINT16_MAX)
        return false;
    bgfx::setViewFrameBuffer(copy_view_, target);
    bgfx::setViewRect(copy_view_, 0, 0, width_, height_);
    return true;
}

uint16_t Temporal::copy_view(shim::Device &device)
{
    begin_scene_frame(device);
    return open_views(device) ? copy_view_ : UINT16_MAX;
}

void Temporal::set_copy_motion(const D3DMATRIX &world, const D3DMATRIX &view, const D3DMATRIX &proj,
                               const fx::RowMatrix &fix_jittered, const fx::RowMatrix &fix)
{
    // The draw's camera of the previous frame is the scene's; without one (the first frame after a cut) the camera
    // stood still. Its previous world is the game's absolute one: in the previous frame's device world it stood
    // relative to that frame's origin.
    const fx::RowMatrix &before_view = previous_camera_ ? previous_view_ : view_;
    const fx::RowMatrix &before_proj = previous_camera_ ? previous_proj_ : proj_;
    const glm::dvec3 &before_origin = previous_camera_ ? previous_origin_ : origin_;
    fx::RowMatrix before_world = *previous_world_;
    for (int i = 0; i < 3; ++i)
        before_world[12 + i] -= before_origin[i];
    velocity_.SetMotion(
        fx::MotionMatrix(Row(world), Row(view), Row(proj), fix_jittered, before_world, before_view, before_proj, fix));
}

void Temporal::scene_complete(shim::Device &device)
{
    if (!on_ || !camera_seen_)
        return;
    begin_scene_frame(device);
    scene_time_ = std::chrono::steady_clock::now();
    if (!open_views(device))
        return;
    const auto &context = shim::Context::instance();
    const bool flip = context.flip_y(), homogeneous = context.caps()->homogeneousDepth;
    const fx::RowMatrix fix_jittered = fx::ClipFixup(width_, height_, flip, homogeneous, 0.0, jitter_);
    const fx::RowMatrix fix = fx::ClipFixup(width_, height_, flip, homogeneous, 0.0, {0.0f, 0.0f});
    // A still point of this frame's device world stood, in the previous frame's, as far off as the origin moved: the
    // camera's step, which the game keeps out of the view.
    fx::RowMatrix before_world = kIdentity;
    if (previous_camera_)
        for (int i = 0; i < 3; ++i)
            before_world[12 + i] = origin_[i] - previous_origin_[i];
    const auto motion =
        fx::MotionMatrix(kIdentity, view_, proj_, fix_jittered, before_world, previous_camera_ ? previous_view_ : view_,
                         previous_camera_ ? previous_proj_ : proj_, fix);
    velocity_.SubmitCamera(camera_view_, device.back_depth->store->handle, width_, height_, motion);
}

void Temporal::end_frame(bool scene_frame)
{
    ++presented_;
    previous_camera_ = on_ && scene_frame && camera_seen_;
    if (previous_camera_)
    {
        previous_view_ = view_;
        previous_proj_ = proj_;
        previous_origin_ = origin_;
        previous_scene_time_ = scene_time_;
        ++index_;
    }
    camera_seen_ = false;
}

} // namespace storm::effects

namespace storm::render
{

uint32_t MotionFrame()
{
    return effects::Host::instance().temporal().presented();
}

PreviousWorld::PreviousWorld(const glm::mat4 *world)
{
    effects::Temporal &temporal = effects::Host::instance().temporal();
    previous_ = temporal.previous_world();
    std::optional<fx::RowMatrix> mine;
    if (world)
    {
        fx::RowMatrix m; // glm's storage is D3D's row order
        for (int i = 0; i < 16; ++i)
            m[i] = (*world)[i / 4][i % 4];
        mine = m;
    }
    temporal.set_previous_world(mine);
}

PreviousWorld::~PreviousWorld()
{
    effects::Host::instance().temporal().set_previous_world(previous_);
}

} // namespace storm::render
