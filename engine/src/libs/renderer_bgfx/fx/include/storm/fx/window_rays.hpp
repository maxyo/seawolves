// The daylight seen in the air before a room's windows: a beam from each window (fx::InteriorLight::Window), drawn into
// the target of the lamps' glows (PostChain::SubmitGlows). Design: fx/README.md, "Window rays".
#pragma once

#include "storm/fx/halos.hpp"
#include "storm/fx/interior_light.hpp"

#include <glm/glm.hpp>

#include <span>

namespace storm::fx
{

class WindowRays
{
  public:
    ~WindowRays();
    bool Prepare(int &budget);
    struct Camera
    {
        std::array<float, 16> view;       // D3D's, row vectors, from the world of the rays
        std::array<float, 16> projection; // the backend's, row vectors
    };
    // `color`: the light of a full beam, linear light of the picture as it is shown.
    void Draw(bgfx::ViewId view, const Camera &camera, const Halos::Scene &scene, std::span<const WindowRay> rays,
              const glm::vec3 &color);
    void Shutdown();

  private:
    bgfx::ProgramHandle program_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_ray_ = BGFX_INVALID_HANDLE, s_depth_ = BGFX_INVALID_HANDLE;
    uint32_t unbuffered_ = 0;
};

} // namespace storm::fx
