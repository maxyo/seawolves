#pragma once

// The sea's surface height around the camera in a location (render::EffectsSeaHeight), for what keeps a history of
// where the water reached (the shore's wetness): the sea port's own surface (shaders/include/sea_surface.sh, with the
// shore's breaking waves) over a square of the sea's choosing, seen from above once a frame into a kSize² R16F target:
// each texel the surface's height above the still level, or far below it where the place's shore field does not
// cover the texel (no water reaches there). A device that cannot render into R16F has none (logged once).
// The swash's (swash_chart.hpp) is drawn over a square of its own side with the surf as well: two RGBA16F targets, the
// first (height, the shore field's coverage, the shoreward direction x, z), the second (the breakers' phase without
// the clock's whole turns, their lull) as the sea port's seaBreakerInputs gives them (sea_surface.sh).

#include "storm/render/effects.hpp"

#include <bgfx/bgfx.h>

#include <cstdint>

namespace storm::shim
{
struct Device;
}

namespace storm::effects
{

class SeaHeight
{
  public:
    static constexpr uint16_t kSize = 256;
    static constexpr float kSide = 64.0f; // metres the square spans, centred on the camera
    // Grid points along a side (0.5 m apart): the waves' run up a beach, not the finest cascade's ripples; each point
    // runs the sea's whole vertex surface code up to four times (vs_sea_height.sc).
    static constexpr uint16_t kGrid = 129;

    // `surf`: also the surf (the swash's).
    explicit SeaHeight(bool surf = false) : surf_(surf)
    {
    }
    SeaHeight(const SeaHeight &) = delete;
    SeaHeight &operator=(const SeaHeight &) = delete;

    // Within the sea's draw (Host::prepare_sea: the device holds the sea port's registers and vertex textures): draws
    // the square around the sea frame's camera once per `frame` and fills `height` (its square and texture). False:
    // no height this frame (unsupported device, the CPU displaces the sea, no view left).
    bool Render(shim::Device &device, const render::EffectsSeaFrame &sea, uint32_t frame,
                render::EffectsSeaHeight &height);
    void Shutdown();
    // The side of the square the next Render draws (metres; kSide until set).
    void set_side(float side)
    {
        side_ = side;
    }
    // The surf target of the last Render (invalid without `surf`).
    bgfx::TextureHandle Surf() const
    {
        return surf_texture_;
    }

  private:
    bool Create();

    bool surf_ = false;
    float side_ = kSide;
    bgfx::TextureHandle texture_ = BGFX_INVALID_HANDLE, surf_texture_ = BGFX_INVALID_HANDLE;
    float origin_x_ = 0.0f, origin_z_ = 0.0f; // the square drawn in frame_
    bgfx::FrameBufferHandle frame_buffer_ = BGFX_INVALID_HANDLE;
    bgfx::VertexBufferHandle vertices_ = BGFX_INVALID_HANDLE;
    bgfx::IndexBufferHandle indices_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_square_ = BGFX_INVALID_HANDLE;
    uint32_t frame_ = UINT32_MAX;
    bool unsupported_ = false;
    bool cpu_logged_ = false;
};

} // namespace storm::effects
