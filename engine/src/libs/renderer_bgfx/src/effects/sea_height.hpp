#pragma once

// The sea's surface height around the camera in a location (render::EffectsSeaHeight), for what keeps a history of
// where the water reached (the shore's wetness): the sea port's own surface (shaders/include/sea_surface.sh, with the
// shore's breaking waves) over a square of the sea's choosing, seen from above once a frame into a kSize² R16F target:
// each texel the surface's height above the still level, or far below it where the place's shore field does not
// cover the texel (no water reaches there). A device that cannot render into R16F has none (logged once).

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
    // Grid points along a side (0.56 m apart over the square and its margins): the waves' run up a beach, not the
    // finest cascade's ripples; each point runs the sea's whole vertex surface code.
    static constexpr uint16_t kGrid = 129;
    // Metres beyond the square the grid reaches, so water pushed in by the choppy displacement (at most ~3 m in a
    // storm's crests) still covers its edge.
    static constexpr float kMargin = 4.0f;

    SeaHeight() = default;
    SeaHeight(const SeaHeight &) = delete;
    SeaHeight &operator=(const SeaHeight &) = delete;

    // Within the sea's draw (Host::prepare_sea: the device holds the sea port's registers and vertex textures): draws
    // the square around the sea frame's camera once per `frame` and fills `height` (its square and texture). False:
    // no height this frame (unsupported device, the CPU displaces the sea, no view left).
    bool Render(shim::Device &device, const render::EffectsSeaFrame &sea, uint32_t frame,
                render::EffectsSeaHeight &height);
    void Shutdown();

  private:
    bool Create();

    bgfx::TextureHandle texture_ = BGFX_INVALID_HANDLE, depth_ = BGFX_INVALID_HANDLE;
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
