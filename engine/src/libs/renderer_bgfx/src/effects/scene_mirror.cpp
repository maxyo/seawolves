#include "scene_mirror.hpp"

#include "effects/effects.hpp"
#include "../shim/device.hpp"
#include "../shim/shim.hpp"
#include "storm/render/depth_stencil.hpp"
#include "storm/render/log.hpp"
#include "storm/render/mirror_camera.hpp"

#include <algorithm>
#include <cstring>

namespace storm::effects
{
namespace
{
glm::mat4 Matrix(const D3DMATRIX &m)
{
    glm::mat4 g;
    memcpy(&g[0][0], &m.m[0][0], sizeof(float) * 16);
    return g;
}
} // namespace

std::optional<render::EffectsSeaMirror> SceneMirror::request(shim::Device &device, float level, float widen)
{
    const uint32_t frame = shim::Context::instance().submitted_frames();
    requested_ = frame;
    level_ = level;
    widen_ = widen;
    if (!ready(device))
        return std::nullopt;
    return frame_;
}

bool SceneMirror::ready(shim::Device &device)
{
    const uint32_t frame = shim::Context::instance().submitted_frames();
    if (opened_ == frame)
        return view_ != UINT16_MAX;
    if (failed_ || requested_ == UINT32_MAX || frame - requested_ > 1)
        return false;
    opened_ = frame;
    view_ = UINT16_MAX;
    return open(device);
}

bool SceneMirror::open(shim::Device &device)
{
    const shim::TexStore &scene = *device.back_color->store;
    const uint16_t width = static_cast<uint16_t>(std::max<uint32_t>(scene.width / 2, 1));
    const uint16_t height = static_cast<uint16_t>(std::max<uint32_t>(scene.height / 2, 1));
    if ((width != width_ || height != height_) && !make_target(width, height))
        return false;
    const bgfx::ViewId view = device.side_view("fx sea mirror", colour_.idx);
    if (view == UINT16_MAX)
        return false; // the view budget is spent: side_view said so
    device.schedule.write(view, depth_.idx);
    bgfx::setViewFrameBuffer(view, target_);
    bgfx::setViewRect(view, 0, 0, width_, height_);
    bgfx::setViewClear(view, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x00000000, 1.0f, 0);
    bgfx::touch(view);
    view_ = view;

    // The camera of the scene's draws (the device's world is camera-relative: Lighting::world_origin).
    const glm::mat4 sceneView = Matrix(device.s.view);
    const glm::mat4 projection = Matrix(device.s.proj);
    const glm::mat4 inverseView = glm::inverse(sceneView);
    device_level_ = level_ - Host::instance().lighting().world_origin().y;
    const render::MirrorCamera camera =
        render::MirrorOf(glm::vec3(inverseView[3]), glm::normalize(glm::vec3(inverseView[2])),
                         glm::normalize(glm::vec3(inverseView[1])), device_level_, projection, widen_);
    const glm::mat4 oblique = render::WaterNear(camera, camera.projection, device_level_);
    to_clip_ = glm::dmat4(oblique) * glm::dmat4(camera.view);
    frame_.texture = colour_.idx;
    frame_.depth = depth_.idx;
    frame_.rows = render::ClipRows(oblique, camera.view); // its depth is the oblique projection's
    frame_.margin = camera.margin;
    return true;
}

bool SceneMirror::make_target(uint16_t width, uint16_t height)
{
    release_target();
    const bgfx::Caps *caps = shim::Context::instance().caps();
    constexpr uint16_t kTarget = BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER;
    // The depth is read by the water look, as the shim's depth surfaces are (the reflection cube's).
    const bgfx::TextureFormat::Enum depthFormat = render::DepthStencilFormat();
    if (caps && (caps->formats[bgfx::TextureFormat::RGBA8] & kTarget) && (caps->formats[depthFormat] & kTarget))
    {
        colour_ = bgfx::createTexture2D(width, height, false, 1, bgfx::TextureFormat::RGBA8,
                                        BGFX_TEXTURE_RT | BGFX_SAMPLER_UVW_CLAMP);
        depth_ = bgfx::createTexture2D(width, height, false, 1, depthFormat,
                                       BGFX_TEXTURE_RT | BGFX_SAMPLER_UVW_CLAMP | BGFX_SAMPLER_POINT);
        const bgfx::TextureHandle attachments[] = {colour_, depth_};
        if (bgfx::isValid(colour_) && bgfx::isValid(depth_))
            target_ = bgfx::createFrameBuffer(2, attachments, false);
    }
    if (!bgfx::isValid(target_))
    {
        render::Log().error("effects: the scene mirror's {}x{} target cannot be made: the water reflects the "
                            "reflection layers' mirror",
                            width, height);
        release_target();
        failed_ = true;
        return false;
    }
    width_ = width;
    height_ = height;
    return true;
}

void SceneMirror::release_target()
{
    for (bgfx::FrameBufferHandle *handle : {&target_})
        if (bgfx::isValid(*handle))
            bgfx::destroy(*handle), *handle = BGFX_INVALID_HANDLE;
    for (bgfx::TextureHandle *handle : {&colour_, &depth_})
        if (bgfx::isValid(*handle))
            bgfx::destroy(*handle), *handle = BGFX_INVALID_HANDLE;
    width_ = height_ = 0;
}

void SceneMirror::shutdown()
{
    release_target();
    requested_ = opened_ = UINT32_MAX;
    view_ = UINT16_MAX;
    failed_ = false;
}

} // namespace storm::effects
