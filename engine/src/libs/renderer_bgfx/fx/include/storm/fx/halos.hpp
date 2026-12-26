// The glows of a frame's lamps (Caribbean Legend's "fonar" corona, render::EffectsHalo): camera-facing quads into a
// target of their own that the post chain's composite lays over the finished picture, each whole in the share its lamp
// is seen. Design: fx/README.md, "Lamp halos".
#pragma once

#include "storm/fx/halo_shape.hpp"

#include <bgfx/bgfx.h>

#include <array>
#include <cstdint>
#include <span>

namespace storm::fx
{

struct Halo
{
    std::array<float, 3> centre; // view space, D3D's: +z ahead
    float body;                  // the lamp's own half size, which does not hide it
    HaloShape shape;
    std::array<float, 3> color;       // linear light of the picture as it is shown, 1: its white
    std::array<float, 16> projection; // the backend's, row vectors
};

class Halos
{
  public:
    ~Halos();
    // Loads the program within the frame's budget of program links; true once loaded.
    bool Prepare(int &budget);
    // The finished scene, whose depth hides lamps.
    struct Scene
    {
        bgfx::TextureHandle depth = BGFX_INVALID_HANDLE;
        uint16_t width = 0, height = 0;
    };
    // Into `view`, a cleared target of `height` texels that takes the light of the glows over each other.
    void Draw(bgfx::ViewId view, uint16_t height, const Scene &scene, std::span<const Halo> halos);
    void Shutdown();

  private:
    bool Quad(const Halo &halo, float half);

    bgfx::ProgramHandle program_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_halo_ = BGFX_INVALID_HANDLE, u_halo_shape_ = BGFX_INVALID_HANDLE,
                        u_halo_seen_ = BGFX_INVALID_HANDLE, s_depth_ = BGFX_INVALID_HANDLE;
    uint32_t unbuffered_ = 0;
};

} // namespace storm::fx
