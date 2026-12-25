// The glows of a frame's lamps (Caribbean Legend's "fonar" corona, render::EffectsHalo): camera-facing quads into a
// target of their own that the post chain's composite lays over the finished picture, each whole in the share its lamp
// is seen. Design: fx/README.md, "Lamp halos".
#pragma once

#include "storm/fx/halo_shape.hpp"

#include <bgfx/bgfx.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <span>
#include <vector>

namespace storm::fx
{

struct Halo
{
    std::array<float, 3> place;  // world: the lamp is known by it from frame to frame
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
    // Once a frame, both with its glows: Ask into `view` over the scene's depth when the world is complete, Draw into
    // `view`, a cleared target of `height` texels that takes the light of the glows over each other
    // (false: none is seen, nothing drawn).
    void Ask(bgfx::ViewId view, std::span<const Halo> halos);
    bool Draw(bgfx::ViewId view, uint16_t height, std::span<const Halo> halos);
    void Shutdown();

  private:
    // What is known of a lamp's visibility: an occlusion query of a small quad at the lamp, answered some frames later.
    struct Lamp
    {
        std::array<float, 3> place{};
        bgfx::OcclusionQueryHandle query = BGFX_INVALID_HANDLE;
        uint32_t asked = 0;  // frames since the first question
        bool known = false;  // answered at least once
        float shown = 0.0f;  // 0..1, follows the answer over kFadeSeconds
        bool claimed = true; // drawn this frame
    };
    Lamp *Find(const Halo &halo);
    bool Quad(const Halo &halo, float half, float z, float extent);
    bool Glow(bgfx::ViewId view, uint16_t height, const Halo &halo, float shown);

    bgfx::ProgramHandle program_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_halo_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_halo_shape_ = BGFX_INVALID_HANDLE;
    std::vector<Lamp> lamps_;
    std::chrono::steady_clock::time_point drawn_{};
    uint32_t next_asked_ = 0; // whose turn it is when there are more lamps than questions a frame
    uint32_t unbuffered_ = 0;
    bool unanswered_logged_ = false;
};

} // namespace storm::fx
