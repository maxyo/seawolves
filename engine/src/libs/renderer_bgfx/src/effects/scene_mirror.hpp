// The sea's mirror of the whole scene (fx::SeaReflections::Full): its target, its view and camera of the frame. The
// shim copies the scene's draws into it (Device::scene_copies). Design: renderer_bgfx/README.md, "Scene mirror".
#pragma once

#include "scene_copy.hpp"
#include "storm/render/effects.hpp"

#include <optional>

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

    const SceneCopy &copy() const
    {
        return copy_;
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

    void shutdown();

  private:
    bool open(shim::Device &device);

    uint32_t requested_ = UINT32_MAX; // the frame the sea last asked in
    uint32_t opened_ = UINT32_MAX;    // the frame the mirror's view was opened in
    float level_ = 0.0f, widen_ = 0.0f;
    float device_level_ = 0.0f;
    bool ready_ = false; // it was: the frame has a mirror
    render::EffectsSeaMirror frame_;
    SceneCopy copy_;
};

} // namespace storm::effects
