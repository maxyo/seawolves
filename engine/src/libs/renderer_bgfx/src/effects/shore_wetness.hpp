#pragma once

// The shore's wetness history (Caribbean Legend's fft shore wetness): over the sea height's square
// (render::EffectsSeaHeight, the same texels) the wetness at kHeights heights above the still level, raised where the
// displaced water reaches each height and dried after, once a frame into one of two RGBA16F 2D arrays (ping-pong):
// layer 0 the darkening's wetness, layer 1 the film's, a height per channel. The material programs read the array
// written by the last update at unit 8 (Lighting::bind_unit8). A device that cannot render into RGBA16F array layers
// has none (logged once): the shore keeps its resting state.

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

class ShoreWetness
{
  public:
    // RGBA: one height per channel, 0, step, 2 step, 3 step above the still level.
    static constexpr int kHeights = 4;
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

    // Once a frame after the sea's height of `height` was drawn: wets and dries the history by `dt` game seconds with
    // the game's numbers into the array the scene did not read last, ahead of the scene (a view of the Target lane).
    // Returns that history; none on an unsupported device.
    std::optional<History> Update(shim::Device &device, const render::EffectsSeaHeight &height,
                                  const render::EffectsShoreWetness &wetness, float dt, uint32_t frame);
    void Shutdown();

  private:
    bool Create();

    std::array<bgfx::TextureHandle, 2> arrays_{{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    std::array<bgfx::FrameBufferHandle, 2> frame_buffers_{{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    History last_{}; // the array the last update wrote and its square (texture invalid: none yet)
    int next_ = 0;   // the array the next update writes
    bgfx::VertexBufferHandle triangle_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_shore_ = BGFX_INVALID_HANDLE, s_previous_ = BGFX_INVALID_HANDLE,
                        s_height_ = BGFX_INVALID_HANDLE;
    uint32_t frame_ = UINT32_MAX;
    bool unsupported_ = false;
};

} // namespace storm::effects
