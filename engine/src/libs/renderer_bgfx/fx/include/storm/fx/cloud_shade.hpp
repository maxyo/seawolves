// The shadows of the fair-weather clouds on the land and the sea (shaders/include/fx_cloud_shade.sh): what the shader
// reads, from the sun, the clouds' cover and how far the wind has carried them. Nothing here touches the GPU.
#pragma once

#include <storm_glm.h>

#include <array>

namespace storm::fx
{

inline constexpr float kCloudShadeCell = 170.0f;   // metres a side of the noise's cells
inline constexpr double kCloudShadePeriod = 289.0; // cells the noise repeats after (FX_CLOUD_PERIOD)

struct CloudShadeInput
{
    glm::vec3 sun_dir{0.0f, 1.0f, 0.0f}; // towards it
    float cover = 0.0f;                  // the sky's share under fair-weather clouds
    float sun_shown = 1.0f;              // how much of the sun no rain cloud and no overcast hides
    glm::dvec2 shift{0.0};               // metres the wind has carried the shadows (x, z)
};

// The sun's share a cloud takes and the noise its edge runs over ([2] of u_fxClouds); x 0: no shadows.
glm::vec4 CloudShadeLook(const CloudShadeInput &input);

using CloudShadeRows = std::array<glm::vec4, 3>; // u_fxClouds

// u_fxClouds for points in the space of `view` (D3D row vectors: the device's world -> view), the device's world
// beginning at `origin` in the absolute one.
CloudShadeRows CloudShadeUniform(const CloudShadeInput &input, const std::array<float, 16> &view,
                                 const glm::vec3 &origin);

} // namespace storm::fx
