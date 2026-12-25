// Temporal anti-aliasing in the scene (fx/README.md, "Temporal anti-aliasing"): the frame's jitter of the scene's
// draws, the scene's camera of this frame and of the one before, and the motion vectors (fx::Velocity): the camera's
// pass over the scene's depth and the copies of the draws whose world matrix of the previous frame was handed over
// (render::PreviousWorld). The copies are submitted by the shim (Device::submit_velocity).
#pragma once

#include "storm/fx/temporal.hpp"
#include "storm/fx/temporal_upscale.hpp"
#include "storm/fx/velocity.hpp"

#include <storm_glm.h> // D3DMATRIX

#include <array>
#include <chrono>
#include <optional>

namespace storm::shim
{
struct Device;
}

namespace storm::effects
{

class Temporal
{
  public:
    void configure(bool on)
    {
        on_ = on;
    }
    bool on() const
    {
        return on_;
    }
    // The programs of the camera's pass and of the copies (counts against `budget`).
    bool prepare(shim::Device &device, int &budget);
    // The jitter of a draw into the device's current target, in pixels of it: the frame's in the scene, else none.
    std::array<float, 2> jitter(const shim::Device &device);
    // A perspective draw into the scene with this projection; `camera` is the game's camera view
    // (render::SetEffectsCameraView): draws in camera space have an identity view of their own (Device::begin_draw).
    // `origin`: the camera's (render::SetEffectsCameraView): the device world's origin in the game's absolute world,
    // the camera's position, which the game moves into every world matrix and leaves out of the view.
    void scene_camera(const glm::mat4 &camera, const D3DMATRIX &proj, const glm::vec3 &origin);
    // A draw with this view sees the scene's camera: its copy's motion holds (Device::velocity_program).
    bool camera_view(const D3DMATRIX &view) const;
    // The upscaler's inputs of this frame (fx::PostChain::Frame::temporal): none (no velocity) when nothing was
    // jittered. `projection`: the scene's (Host::PostTargets::projection).
    fx::TemporalUpscale::Input upscale_input(bgfx::TextureHandle depth, const std::array<float, 16> &projection) const;
    // render::PreviousWorld.
    const std::optional<fx::RowMatrix> &previous_world() const
    {
        return previous_world_;
    }
    void set_previous_world(const std::optional<fx::RowMatrix> &world)
    {
        previous_world_ = world;
    }
    // The view of this frame's copies of moving draws, opened with the camera's before it at the first copy;
    // UINT16_MAX when there is none (the view budget is spent).
    uint16_t copy_view(shim::Device &device);
    // The uniforms of the copy about to be submitted: the draw's matrices and its fix-up with and without the jitter.
    void set_copy_motion(const D3DMATRIX &world, const D3DMATRIX &view, const D3DMATRIX &proj,
                         const fx::RowMatrix &fix_jittered, const fx::RowMatrix &fix);
    // At the scene's end (Device::scene_complete): the camera's pass over the scene's depth.
    void scene_complete(shim::Device &device);
    bgfx::TextureHandle velocity() const
    {
        return velocity_.Texture();
    }
    void end_frame(bool scene_frame);
    // The frames presented so far (render::MotionFrame).
    uint32_t presented() const
    {
        return presented_;
    }
    void shutdown()
    {
        velocity_.Shutdown();
    }

  private:
    // The frame's jitter, the scene's size and the frame uniforms, made at the frame's first scene draw.
    void begin_scene_frame(const shim::Device &device);
    bool open_views(shim::Device &device);

    bool on_ = false;
    fx::Velocity velocity_;
    uint32_t presented_ = 0;
    uint32_t index_ = 0;              // the jitter sequence's frame
    uint32_t frame_ = UINT32_MAX;     // the presented frame the members below are of
    std::array<float, 2> jitter_{};   // pixels of the scene picture
    uint16_t width_ = 0, height_ = 0; // the scene picture's
    bool camera_seen_ = false, previous_camera_ = false;
    glm::mat4 scene_view_{}; // as scene_camera() got them, while camera_seen_
    std::array<float, 16> scene_proj_{};
    glm::vec3 scene_origin_{};
    std::chrono::steady_clock::time_point scene_time_{}, previous_scene_time_{};
    fx::RowMatrix view_{}, proj_{}, previous_view_{}, previous_proj_{};
    glm::dvec3 origin_{}, previous_origin_{};
    std::optional<fx::RowMatrix> previous_world_;
    uint16_t camera_view_ = UINT16_MAX, copy_view_ = UINT16_MAX;
};

} // namespace storm::effects
