#pragma once

// The shore's wetness history (Caribbean Legend's fft shore wetness): over the sea height's square
// (render::EffectsSeaHeight, the same texels) the wetness at kHeights heights above the still level, raised where the
// displaced water reaches each height and dried after, into one of two RGBA16F 2D arrays (ping-pong) of 2 x kLayers
// layers: the darkening's wetness in the first kLayers, the film's in the others, four heights per layer. The material
// programs read the array written by the last update at unit 8 (Lighting::bind_unit8), between the two heights around
// the pixel. Theirs keeps one wetness per column at the ground's own height; ours keeps a column of heights (any
// surface up a rock is read too), close enough that the band above the waterline, which goes from wet to dry within 15
// cm, is not lost between two of them. A device that cannot render into four RGBA16F array layers has none (logged
// once): the shore keeps its resting state.

#include "storm/render/effects.hpp"

#include <bgfx/bgfx.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

namespace storm::shim
{
struct Device;
}

namespace storm::effects
{

class ShoreWetness
{
  public:
    // One height per channel, 0, step, 2 step, ... above the still level. Measured on Shore29 (28.11) against their
    // rule at each column's own height: 4 heights left the band 0.2-0.36 m above the waterline at a quarter of its
    // wetness; 16 keep it within 0.05 at every phase of the waves.
    static constexpr int kHeights = 16;
    static constexpr int kLayers = kHeights / 4; // of each quantity
    // The top height: Caribbean Legend's highest surf profile height (Tortuga's 0.68 m; the places' run 0.21..0.68,
    // Models/**/*_surf.json profile.height) plus fft_shore_wetness_edge (0.4 m, INI/FFTSettings.json), above which no
    // wave of theirs makes contact.
    static constexpr float kTop = 0.68f + 0.4f;
    static constexpr float kStep = kTop / float(kHeights - 1);

    // What the material programs read: the array written by the last update, over the square it covers.
    struct History
    {
        bgfx::TextureHandle texture = BGFX_INVALID_HANDLE;
        float origin_x = 0.0f, origin_z = 0.0f, side = 0.0f;
    };

    ShoreWetness() = default;
    ShoreWetness(const ShoreWetness &) = delete;
    ShoreWetness &operator=(const ShoreWetness &) = delete;

    // Once a frame after the sea's height of `height` was drawn: takes `dt` game seconds and, once they add up to a
    // step a half float can dry by (step()), wets and dries the history by them with the game's numbers into the array
    // the scene did not read last, ahead of the scene (views of the Target lane). Returns the last history; none on an
    // unsupported device.
    std::optional<History> Update(shim::Device &device, const render::EffectsSeaHeight &height,
                                  const render::EffectsShoreWetness &wetness, float dt, uint32_t frame);
    void Shutdown();

    // The game seconds of one update: the least that dries the wetness by kSteps half-float steps near 1 (2^-11), so
    // a frame's drying (0.0001 at 1000 frames a second) is not rounded away and a step's rounding stays under 1/16.
    static float step(const render::EffectsShoreWetness &wetness)
    {
        constexpr float kSteps = 8.0f;
        return kSteps / 2048.0f * std::min(wetness.drying, wetness.film_drying);
    }

  private:
    bool Create();

    std::array<bgfx::TextureHandle, 2> arrays_{{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    // Per array: the darkening's layers, the film's.
    bgfx::FrameBufferHandle frame_buffers_[2][2] = {{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE},
                                                    {BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    History last_{}; // the array the last update wrote and its square (texture invalid: none yet)
    int next_ = 0;   // the array the next update writes
    bgfx::VertexBufferHandle triangle_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_shore_ = BGFX_INVALID_HANDLE, s_previous_ = BGFX_INVALID_HANDLE,
                        s_height_ = BGFX_INVALID_HANDLE;
    uint32_t frame_ = UINT32_MAX;
    float pending_ = 0.0f; // game seconds not yet taken by an update
    bool unsupported_ = false;
};

} // namespace storm::effects
