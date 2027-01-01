#include "scene_copy.hpp"

#include "../shim/device.hpp"
#include "../shim/shim.hpp"
#include "storm/render/depth_stencil.hpp"

#include <cstring>

namespace storm::effects
{

glm::mat4 SceneMatrix(const float (&m)[4][4])
{
    glm::mat4 g;
    memcpy(&g[0][0], &m[0][0], sizeof(float) * 16);
    return g;
}

bool SceneCopy::make(uint16_t width, uint16_t height)
{
    if (failed_)
        return false;
    if (bgfx::isValid(target_) && width == width_ && height == height_)
        return true;
    release();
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
        release();
        failed_ = true;
        return false;
    }
    width_ = width;
    height_ = height;
    return true;
}

bool SceneCopy::open(shim::Device &device, const char *name, uint32_t rgba)
{
    view_ = device.side_view(name, colour_.idx);
    if (view_ == UINT16_MAX)
        return false;
    device.schedule.write(view_, depth_.idx);
    bgfx::setViewFrameBuffer(view_, target_);
    bgfx::setViewRect(view_, 0, 0, width_, height_);
    bgfx::setViewClear(view_, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, rgba, 1.0f, 0);
    bgfx::touch(view_);
    return true;
}

void SceneCopy::release()
{
    if (bgfx::isValid(target_))
        bgfx::destroy(target_);
    target_ = BGFX_INVALID_HANDLE;
    for (bgfx::TextureHandle *handle : {&colour_, &depth_})
        if (bgfx::isValid(*handle))
            bgfx::destroy(*handle), *handle = BGFX_INVALID_HANDLE;
    width_ = height_ = 0;
}

void SceneCopy::shutdown()
{
    release();
    view_ = UINT16_MAX;
    failed_ = false;
}

} // namespace storm::effects
