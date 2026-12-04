// The scene's motion vectors for the temporal upscaler (fx/README.md, "Temporal anti-aliasing"): an RG16F texture of
// the scene's size, each pixel's motion since the previous frame in texture coordinates (fx_motion.sh).
// SubmitCamera() writes every pixel from the scene's depth as the camera moved; the renderer draws the moving
// surfaces' own motion over it, copies of their draws into CopyTarget() tested equal against the scene's depth.
#pragma once

#include <bgfx/bgfx.h>

#include <array>
#include <cstdint>

namespace storm::fx
{

class Velocity
{
  public:
    Velocity() = default;
    Velocity(const Velocity &) = delete;
    Velocity &operator=(const Velocity &) = delete;
    ~Velocity();

    // The camera pass's program for the settings switch (counts one against `budget` when it has to load).
    bool Prepare(int &budget);
    // The frame's uniforms of every velocity program: u_fxMotionFrame (fx_velocity.sh) for a scene of `width` x
    // `height` pixels.
    void SetFrame(uint16_t width, uint16_t height, float y_sign, bool homogeneous_depth,
                  const std::array<float, 2> &jitter_pixels);
    // The draw's u_fxMotion (fx::MotionMatrix), before its submit.
    void SetMotion(const std::array<float, 16> &motion);
    // Every pixel of the scene `scene_depth` of `width` x `height`, reprojected by `motion` (the camera's
    // fx::MotionMatrix), in `view`. False when nothing could be submitted.
    bool SubmitCamera(bgfx::ViewId view, bgfx::TextureHandle scene_depth, uint16_t width, uint16_t height,
                      const std::array<float, 16> &motion);
    // The target with `scene_depth` as its depth attachment, for the moving draws' copies; invalid when it cannot be
    // made. `depth_key` tells a new depth texture from an old one whose handle bgfx gave out again.
    bgfx::FrameBufferHandle CopyTarget(bgfx::TextureHandle scene_depth, uint64_t depth_key, uint16_t width,
                                       uint16_t height);
    bgfx::TextureHandle Texture() const
    {
        return texture_;
    }
    void Shutdown();

  private:
    bool EnsureTexture(uint16_t width, uint16_t height);
    bgfx::TextureHandle texture_ = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle target_ = BGFX_INVALID_HANDLE;      // the texture alone
    bgfx::FrameBufferHandle copy_target_ = BGFX_INVALID_HANDLE; // with copy_depth_
    uint64_t copy_depth_ = 0;
    uint16_t width_ = 0, height_ = 0;
    bgfx::ProgramHandle program_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_depth_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_motion_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_frame_ = BGFX_INVALID_HANDLE;
    std::array<float, 8> frame_{};
};

} // namespace storm::fx
