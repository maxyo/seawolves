// A game's interior light on the GPU (fx/interior_light.hpp; shaders/include/ff_interior.sh): the probes of the hour
// as the room light at unit 8 of the interior families and the volume's uniforms, and the camera's exposure inside.
#pragma once

#include "storm/fx/interior_light.hpp"

#include <bgfx/bgfx.h>

#include <array>
#include <optional>

namespace storm::effects
{

class InteriorLight
{
  public:
    void shutdown();
    // The place's (render::EffectsLocationGeometry::interior_light); null: none.
    void set(const fx::InteriorLight *light);
    // The shares of the periods of the day this frame (environment::State::periods): the probes are theirs mixed.
    void set_periods(const std::array<float, 4> &shares);
    // The camera this frame (absolute world).
    void set_eye(const glm::vec3 &eye)
    {
        eye_ = eye;
    }
    // The EV the volume adds to the camera's exposure where the camera stands (0 outside, or without one).
    float exposure_ev() const;
    // A draw of an interior family: u_fxInterior and the probes at the room light's unit; false (u_fxInterior off,
    // the unit left to the caller) without the light or its texture.
    bool bind();

  private:
    void upload();
    std::optional<fx::InteriorLight> light_;
    std::array<float, 4> shares_{0.0f, 1.0f, 0.0f, 0.0f}, built_{-1.0f, -1.0f, -1.0f, -1.0f};
    glm::vec3 eye_{0.0f};
    bool dirty_ = false, reported_ = false;
    bgfx::TextureHandle map_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_room_ = BGFX_INVALID_HANDLE, u_interior_ = BGFX_INVALID_HANDLE;
    std::array<std::array<float, 4>, 6> uniforms_{};
};

} // namespace storm::effects
