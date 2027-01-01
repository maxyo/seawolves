// A second picture of the scene's draws (Device::scene_copies, submit_scene_copy): its colour and depth target,
// its view of the frame and its camera. The sea's mirror (scene_mirror.hpp) and what lies under the sea
// (sea_underlay.hpp) are such copies. Design: renderer_bgfx/README.md, "Scene mirror" and "Under the sea".
#pragma once

#include <bgfx/bgfx.h>
#include <storm_glm.h>

#include <array>

namespace storm::shim
{
struct Device;
}

namespace storm::effects
{

class SceneCopy
{
  public:
    // The target at this size, made when it is not there. False: the device cannot make it (the caller says what is
    // drawn instead; it is not tried again until shutdown()).
    bool make(uint16_t width, uint16_t height);
    // This frame's view on the target, cleared to `rgba` and the far plane: a side view, ahead of the scene's. False:
    // the view budget is spent (Device::side_view said so).
    bool open(shim::Device &device, const char *name, uint32_t rgba);
    // The camera of the copies: the device's world -> clip space before the backend's fix-up, and the sub-pixel shift
    // of the fix-up (ClipFixup).
    void look(const glm::dmat4 &to_clip, std::array<float, 2> jitter)
    {
        to_clip_ = to_clip;
        jitter_ = jitter;
    }
    void shutdown();

    bool failed() const
    {
        return failed_;
    }
    bgfx::ViewId view() const
    {
        return view_;
    }
    bgfx::FrameBufferHandle target() const
    {
        return target_;
    }
    bgfx::TextureHandle colour() const
    {
        return colour_;
    }
    bgfx::TextureHandle depth() const
    {
        return depth_;
    }
    uint16_t width() const
    {
        return width_;
    }
    uint16_t height() const
    {
        return height_;
    }
    const glm::dmat4 &to_clip() const
    {
        return to_clip_;
    }
    std::array<float, 2> jitter() const
    {
        return jitter_;
    }

  private:
    void release();

    bgfx::ViewId view_ = UINT16_MAX;
    glm::dmat4 to_clip_{1.0};
    std::array<float, 2> jitter_{};
    bgfx::TextureHandle colour_ = BGFX_INVALID_HANDLE, depth_ = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle target_ = BGFX_INVALID_HANDLE;
    uint16_t width_ = 0, height_ = 0;
    bool failed_ = false;
};

// The renderer's matrix as a glm one (row vectors as stored: a glm column-vector product).
glm::mat4 SceneMatrix(const float (&m)[4][4]);

} // namespace storm::effects
