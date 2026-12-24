// A lamp's glow (Caribbean Legend's "fonar" corona, render::EffectsHalo): a camera-facing quad drawn right after the
// lamp's object into the same view, added over the picture where its point is not hidden. Design: fx/README.md,
// "Lamp halos".
#pragma once

#include "storm/fx/halo_shape.hpp"

#include <bgfx/bgfx.h>

#include <array>

namespace storm::fx
{

class Halos
{
  public:
    ~Halos();
    // Loads the program within the frame's budget of program links; true once loaded.
    bool Prepare(int &budget);
    // The corona of `shape` round `centre` (view space, D3D's: +z ahead) in light `color` (linear, at the
    // scene's exposure), projected by `projection` (the backend's, row vectors). False when it is not drawn (at the
    // eye, no program or buffer), into the picture as `scene_out` asks (fx_scene_out.sh, shim::Device::scene_out).
    bool Draw(bgfx::ViewId view, const std::array<float, 3> &centre, const HaloShape &shape,
              const std::array<float, 3> &color, const std::array<float, 16> &projection,
              const std::array<float, 4> &scene_out);
    void Shutdown();

    // The quad's half side in deviations of the wide lobe, which is 1/457 of its middle there.
    static constexpr float kExtent = 3.5f;

  private:
    bgfx::ProgramHandle program_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_halo_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_halo_shape_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_scene_out_ = BGFX_INVALID_HANDLE;
    uint32_t unbuffered_ = 0;
};

} // namespace storm::fx
