// Arm ASR's passes (fx/README.md, "Temporal anti-aliasing"): the jittered scene picture, its depth and its motion
// vectors (velocity.hpp) accumulated into a history at the display size. The CPU side (the per-frame constants, the
// targets and the order of the passes) follows the library's ffxm_fsr2.cpp; shaders/include/fx_asr.sh feeds its
// shaders.
#pragma once

#include <bgfx/bgfx.h>

#include <array>
#include <cstdint>
#include <vector>

namespace storm::fx
{

class TemporalUpscale
{
  public:
    struct Input
    {
        bgfx::TextureHandle color = BGFX_INVALID_HANDLE;    // the scene picture after the composite, jittered
        bgfx::TextureHandle depth = BGFX_INVALID_HANDLE;    // its depth (D3D's range: near 0, far 1)
        bgfx::TextureHandle velocity = BGFX_INVALID_HANDLE; // its motion vectors (fx::Velocity)
        uint16_t render_width = 0, render_height = 0, display_width = 0, display_height = 0;
        std::array<float, 2> jitter{}; // pixels of the scene picture (fx::JitterPixels)
        // The scene's D3D projection: m00, m11 (the field of view), m22, m32 (its near and far planes).
        float proj00 = 1.0f, proj11 = 1.0f, proj22 = 1.0f, proj32 = 0.0f;
        float delta_seconds = 0.0f;
        bool reset = false; // a cut: no history is kept
    };

    TemporalUpscale();
    TemporalUpscale(const TemporalUpscale &) = delete;
    TemporalUpscale &operator=(const TemporalUpscale &) = delete;
    ~TemporalUpscale();

    // Its programs for the settings switch (counts one against `budget` per program created).
    bool Prepare(int &budget);
    // Its passes from `view` on (`view` is advanced past them). The upscaled picture at the display size; invalid when
    // a program or target could not be made (logged once).
    bgfx::TextureHandle Submit(bgfx::ViewId &view, const Input &input);
    // The views Submit() takes at most.
    static constexpr uint16_t kMaxViews = 6;
    void Shutdown();

  private:
    bool EnsureTargets(const Input &input);
    void DestroyTargets();
    void SetConstants(const Input &input);

    std::array<bgfx::ProgramHandle, 5> programs_{}; // luminance, reconstruct, depth clip, lock, accumulate
    bgfx::UniformHandle u_asr_ = BGFX_INVALID_HANDLE, u_spd_ = BGFX_INVALID_HANDLE;
    std::array<bgfx::UniformHandle, 16> samplers_{};
    uint16_t render_width_ = 0, render_height_ = 0, display_width_ = 0, display_height_ = 0;
    // Render size.
    bgfx::TextureHandle previous_depth_ = BGFX_INVALID_HANDLE; // R32U: the reconstructed previous depth (image)
    bgfx::TextureHandle dilated_depth_ = BGFX_INVALID_HANDLE, lock_luma_ = BGFX_INVALID_HANDLE;
    std::array<bgfx::TextureHandle, 2> dilated_motion_{};
    std::array<bgfx::FrameBufferHandle, 2> reconstruct_fb_{};
    bgfx::TextureHandle reactive_ = BGFX_INVALID_HANDLE, prepared_ = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle clip_fb_ = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle luminance_ = BGFX_INVALID_HANDLE; // half the render size, with mips (image at two levels)
    // Display size.
    bgfx::TextureHandle new_locks_ = BGFX_INVALID_HANDLE; // R32F image
    std::array<bgfx::TextureHandle, 2> history_{}, lock_status_{}, luma_history_{};
    bgfx::TextureHandle output_ = BGFX_INVALID_HANDLE;
    std::array<bgfx::FrameBufferHandle, 2> accumulate_fb_{};
    // 1x1 and tables.
    bgfx::TextureHandle exposure_ = BGFX_INVALID_HANDLE, spd_counter_ = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle lanczos_ = BGFX_INVALID_HANDLE, maximum_bias_ = BGFX_INVALID_HANDLE;

    std::array<float, 32> constants_{};
    uint32_t frame_ = 0;         // frames since the last reset (the constants' frame index)
    uint32_t parity_ = 0;        // which of each pair of targets this frame writes
    float jitter_phases_ = 0.0f; // the smoothed jitter sequence length
    bool fresh_ = true;          // the targets were just made: the frame resets
    bool reported_ = false;
    bool programs_made_ = false; // Prepare() made every program it could (a failure is reported by Submit)
};

} // namespace storm::fx
