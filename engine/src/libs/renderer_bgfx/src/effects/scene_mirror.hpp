// The sea's mirror of the whole scene (fx::SeaReflections::Full): its target, its view and camera of the frame. The
// shim copies the scene's draws into it (Device::mirror_takes). Design: renderer_bgfx/README.md, "Scene mirror".
#pragma once

#include "storm/render/effects.hpp"

#include <bgfx/bgfx.h>

#include <optional>

namespace storm::shim
{
struct Device;
}

namespace storm::effects
{

class SceneMirror
{
  public:
    // How far above the still water a draw's lowest point may lie to be mirrored, metres (renderer_bgfx/README.md,
    // "Scene mirror": the draws above it were at most 2 % of the scene's, those below it hold the rigging and towns).
    static constexpr float kReach = 25.0f;

    // The sea's request (render::SceneMirror): this frame's mirror, opened now when no draw of the frame opened it.
    std::optional<render::EffectsSeaMirror> request(shim::Device &device, float level, float widen);
    // Whether this frame has a mirror for the scene's draws: opened at the frame's first such draw while the sea asked
    // for one in this frame or the last.
    bool ready(shim::Device &device);

    bgfx::ViewId view() const
    {
        return view_;
    }
    // The still water in the absolute world (a model node's bounds) and in the device's camera-relative world (a
    // draw's vertices).
    float level() const
    {
        return level_;
    }
    float device_level() const
    {
        return device_level_;
    }
    // The device's world -> the mirror's clip space before the backend's fix-up: the mirrored camera's view and its
    // projection with the near plane on the water (glm's product of the renderer's row-vector matrices).
    const glm::dmat4 &to_clip() const
    {
        return to_clip_;
    }
    uint16_t width() const
    {
        return width_;
    }
    uint16_t height() const
    {
        return height_;
    }

    void shutdown();

  private:
    bool open(shim::Device &device);
    bool make_target(uint16_t width, uint16_t height);
    void release_target();

    uint32_t requested_ = UINT32_MAX; // the frame the sea last asked in
    uint32_t opened_ = UINT32_MAX;    // the frame the mirror's view was opened in
    float level_ = 0.0f, widen_ = 0.0f;
    float device_level_ = 0.0f;
    bgfx::ViewId view_ = UINT16_MAX;
    glm::dmat4 to_clip_{1.0};
    render::EffectsSeaMirror frame_;
    bgfx::TextureHandle colour_ = BGFX_INVALID_HANDLE, depth_ = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle target_ = BGFX_INVALID_HANDLE;
    uint16_t width_ = 0, height_ = 0;
    bool failed_ = false; // the target cannot be made (logged): not tried again
};

} // namespace storm::effects
