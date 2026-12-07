#pragma once

// The swash (Caribbean Legend's shore swash; render::EffectsSwash): the water running up the shore's ground and back
// near the camera, the foam it carries and the parcels of foam it sets off, kept as a chart over a square around the
// camera and stepped once a frame from the chart of the last frame (fs_swash_chart.sc; two RGBA16F targets of kSize x
// 3 kSize, ping-pong). The square's side is twice the reach plus a texel, snapped to whole texels, so a texel keeps its
// world place while the camera moves and the last chart is read at a whole-texel shift. The water and the surf come
// from the sea's surface drawn over the same square (SeaHeight with the surf); the ground from the sea's raster of it,
// uploaded when the sea built it anew. Theirs spans the place's square at 512 texels; ours follows the camera at 256
// (0.55 m at their 70 m reach, their texel at a 280 m place). A device that cannot render into RGBA16F has none
// (logged once).

#include "sea_height.hpp"
#include "storm/render/effects.hpp"

#include <bgfx/bgfx.h>

#include <array>
#include <cstdint>
#include <optional>

namespace storm::shim
{
struct Device;
}

namespace storm::effects
{

class SwashChart
{
  public:
    static constexpr uint16_t kSize = SeaHeight::kSize;

    // What the sea reads: the chart written by the last step, over its square.
    struct Chart
    {
        bgfx::TextureHandle texture = BGFX_INVALID_HANDLE;
        float origin_x = 0.0f, origin_z = 0.0f, side = 0.0f;
    };

    SwashChart() = default;
    SwashChart(const SwashChart &) = delete;
    SwashChart &operator=(const SwashChart &) = delete;

    // The side of the square for `swash`'s reach (metres).
    static float side(const render::EffectsSwash &swash)
    {
        return 2.0f * swash.reach * float(kSize) / float(kSize - 2);
    }

    // Within the sea's draw, once a frame: draws the water over the square around the sea frame's camera and steps the
    // chart by the frame's seconds. None: no chart (unsupported device, no water drawn this frame).
    std::optional<Chart> Update(shim::Device &device, const render::EffectsSeaFrame &sea,
                                const render::EffectsSwash &swash, uint32_t frame);
    void Shutdown();

  private:
    bool Create();
    bool UploadGround(const render::EffectsSwash &swash);

    SeaHeight water_{true};
    std::array<bgfx::TextureHandle, 2> charts_{{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    std::array<bgfx::FrameBufferHandle, 2> frame_buffers_{{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    bgfx::TextureHandle ground_ = BGFX_INVALID_HANDLE;
    uint64_t ground_revision_ = UINT64_MAX;
    Chart last_{};
    int next_ = 0;
    bgfx::VertexBufferHandle triangle_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_swash_ = BGFX_INVALID_HANDLE, s_previous_ = BGFX_INVALID_HANDLE,
                        s_water_ = BGFX_INVALID_HANDLE, s_surf_ = BGFX_INVALID_HANDLE, s_ground_ = BGFX_INVALID_HANDLE;
    uint32_t frame_ = UINT32_MAX;
    bool unsupported_ = false;
};

} // namespace storm::effects
