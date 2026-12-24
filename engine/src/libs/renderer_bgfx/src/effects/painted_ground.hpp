// A painted ground's numbers and maps for the programs that draw it (shaders/include/ff_painted.sh): the material
// programs and the ground's clip.
#pragma once

#include "storm/render/effects.hpp"

#include <bgfx/bgfx.h>

#include <array>
#include <optional>

namespace storm::effects
{

struct PaintedMaps
{
    std::array<float, 20> uniform{};          // u_fxPainted
    std::array<bgfx::TextureHandle, 2> arrays // colour, normal; invalid while they are being made
        {{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    bool ready() const
    {
        return bgfx::isValid(arrays[0]) && bgfx::isValid(arrays[1]);
    }
};
// Nothing when a map cannot be read (reported once): the ground is drawn with its model's own material, as for a
// painting that does not fit its model.
std::optional<PaintedMaps> MapsOf(const render::EffectsPaintedGround &ground);

class PaintedBinding
{
  public:
    // Units 2 and 3; an array still being made is a grey stand-in.
    void bind(const PaintedMaps &maps, uint32_t sampler_flags);
    void shutdown();

  private:
    bgfx::UniformHandle uniform_ = BGFX_INVALID_HANDLE;
    std::array<bgfx::UniformHandle, 2> samplers_{{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    std::array<bgfx::TextureHandle, 2> stand_in_{{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
};

} // namespace storm::effects
