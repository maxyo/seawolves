// A game's interior light on the GPU (fx/interior_light.hpp; shaders/include/ff_interior.sh): the probes of the hour
// as the room light at unit 8 of the interior families and the volumes' uniforms, and the camera's exposure inside.
#pragma once

#include "storm/fx/interior_light.hpp"

#include <bgfx/bgfx.h>

#include <array>
#include <optional>
#include <vector>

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
    // This frame's daylight (0 night .. 1 day) and the sky's light on a wall looking out, for the windows' light; the
    // most windows that light (Settings::interior_windows).
    void set_window_sky(float daylight, const glm::vec3 &sky)
    {
        daylight_ = daylight;
        window_sky_ = sky;
    }
    void set_windows(int most)
    {
        most_windows_ = most;
    }
    // The camera this frame (absolute world).
    void set_eye(const glm::vec3 &eye)
    {
        eye_ = eye;
    }
    // The beams of the windows this frame (fx::MakeWindowRay), of as many as light.
    std::vector<fx::WindowRay> window_rays(const glm::vec3 &to_light, float sun) const;
    // The EV the volumes add to the camera's exposure where the camera stands (0 outside, or without one).
    float exposure_ev() const;
    // A draw of an interior family: u_fxInterior and the probes at the room light's unit; false (u_fxInterior off,
    // the unit left to the caller) without the light or its texture.
    bool bind();

  private:
    void upload();
    std::optional<fx::InteriorLight> light_;
    std::array<float, 4> shares_{0.0f, 1.0f, 0.0f, 0.0f}, built_{-1.0f, -1.0f, -1.0f, -1.0f};
    glm::vec3 eye_{0.0f}, window_sky_{0.0f};
    float daylight_ = 1.0f;
    int most_windows_ = fx::kInteriorWindows;
    bool dirty_ = false, reported_ = false;
    bgfx::TextureHandle map_ = BGFX_INVALID_HANDLE;
    std::array<int, 3> map_size_{};
    bgfx::UniformHandle s_room_ = BGFX_INVALID_HANDLE, u_interior_ = BGFX_INVALID_HANDLE;
    // u_fxInterior (ff_interior.sh): three rows of the frame, then six rows a volume, four a grid of probes and four a
    // window. 48 rows: what the interior families leave of GLES 3.0's 224 vec4 (uniform_budget); one volume with its
    // probes and eight windows fit, each further volume or grid takes windows' places.
    static constexpr size_t kVolumes = 3;
    static constexpr size_t kRows = 48;
    size_t windows_from_ = kVolumes; // the first row after the volumes and grids
    std::array<std::array<float, 4>, kRows> uniforms_{};
};

} // namespace storm::effects
