#pragma once

// A game's FFT ship wake (render::EffectsShipWake), drawn once a frame before the sea in one fragment pass: the hulls'
// emitters per texel of the square, here and at the neighbouring texels for the slope by central differences, into an
// RGBA16F target (rise along x and z, foam, height) that the sea's programs read (sea_wakes.sh). That game's engine
// draws the same in two compute passes (the heights, then their slopes); here the heights are evaluated five times in
// the one pass, which measured cheaper than a second pass and target. Texels a side by the preset (fx::Settings::
// sea_ship_wake); a device that cannot render into RGBA16F has none (logged once) and keeps the hulls' foam wakes
// (fx::SeaWakes). A game whose ships lay foam as patches (render::EffectsShipFoam) has them drawn into the foam after
// that pass, and again into a detail square around the camera at four times the texels, which lies beside the wake's
// square in the same target (the sea has no sampler unit to spare for a second one). For the same reason the swash's
// chart (effects::SwashChart) is copied once a frame into a column right of them; the target is made for the chart
// alone when there is no ship wake.

#include "storm/render/effects.hpp"

#include <bgfx/bgfx.h>

#include <array>
#include <cstdint>

namespace storm::shim
{
struct Device;
}

namespace storm::effects
{

class ShipWake
{
  public:
    ShipWake() = default;
    ShipWake(const ShipWake &) = delete;
    ShipWake &operator=(const ShipWake &) = delete;

    // Draws `wake` (none: no wake square) into a target of `size` texels a side with a column of `chart` texels (width,
    // height; 0: none) for the swash's chart, once per `frame`. False: nothing to sample this frame (unsupported
    // device, no view left).
    bool Render(shim::Device &device, const render::EffectsShipWake *wake_or_none, std::array<uint16_t, 2> chart,
                uint16_t size, uint32_t frame);
    // After Render with a chart column: copies the swash's `chart` (as large as the column) into it. False: none.
    bool CopyChart(shim::Device &device, bgfx::TextureHandle chart);
    // What the sea samples (valid after a true Render): the target, the absolute world x, z of its centre (on whole
    // texels) and its side in metres.
    bgfx::TextureHandle Texture() const
    {
        return surface_;
    }
    std::array<double, 2> Centre() const
    {
        return centre_;
    }
    float Side() const
    {
        return side_;
    }
    // Where in the target the square lies and where the patches' detail square does: x, y the size, z, w the corner
    // (target uv); the detail square's absolute world x, z of its centre and its side in metres (0: none this frame).
    glm::vec4 Rect() const;
    glm::vec4 DetailRect() const;
    glm::vec4 ChartRect() const;
    std::array<double, 2> DetailCentre() const
    {
        return detail_centre_;
    }
    float DetailSide() const
    {
        return detail_side_;
    }
    void Shutdown();

  private:
    // A target of the wake's square of `size` texels, the patches' detail square of `detail` and the swash's chart of
    // `chart` (0: none).
    bool Create(uint16_t size, uint16_t detail, std::array<uint16_t, 2> chart);
    // The foam patches (places in metres from `origin`, absolute world x, z) into the foam (B) of the target `view`
    // draws into: a square of `side` metres around `centre` (absolute), `size` texels a side, its corner in the target
    // at `corner` (gl_FragCoord, texels); into the `detail` square also their freshness (G) and bubbles (R).
    void DrawFoam(shim::Device &device, uint16_t view, const render::EffectsShipFoam &foam,
                  std::array<double, 2> centre, float side, uint16_t size, std::array<uint16_t, 2> corner,
                  glm::dvec2 origin, bool detail);
    void Release();

    uint16_t size_ = 0, detail_size_ = 0, width_ = 0, height_ = 0;
    std::array<uint16_t, 2> chart_{};
    bgfx::TextureHandle surface_ = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle target_ = BGFX_INVALID_HANDLE;
    bgfx::VertexBufferHandle triangle_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_wake_ = BGFX_INVALID_HANDLE;
    // the foam patches' pass (DrawFoam)
    bgfx::UniformHandle u_foam_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_atlas_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_breakup_ = BGFX_INVALID_HANDLE;
    bgfx::VertexLayout foam_layout_;
    // the swash chart's copy (CopyChart)
    bgfx::UniformHandle u_copy_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_copy_ = BGFX_INVALID_HANDLE;
    std::array<double, 2> centre_{};
    float side_ = 0.0f;
    std::array<double, 2> detail_centre_{};
    float detail_side_ = 0.0f;
    uint32_t frame_ = UINT32_MAX;
    bool unsupported_ = false;
};

} // namespace storm::effects
