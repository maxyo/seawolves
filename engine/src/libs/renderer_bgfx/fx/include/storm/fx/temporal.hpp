// Temporal anti-aliasing's inputs on the CPU: the scene camera's sub-pixel jitter and the matrices of the motion
// vectors. Design: fx/README.md, "Temporal anti-aliasing".
#pragma once

#include <array>
#include <cstdint>

namespace storm::fx
{

// The upscaler's jitter sequence (Arm ASR's, FSR 2's): Halton (2, 3), a cycle of 8 times the square of the upscale
// ratio, so each output pixel sees about eight samples.
int32_t JitterPhases(uint32_t render_width, uint32_t display_width);
// The jitter of the frame `index` in pixels of the scene picture, each in [-0.5, 0.5): the upscaler's
// jitterOffset.
std::array<float, 2> JitterPixels(uint32_t index, int32_t phases);

// A D3D matrix: row-vector order, as the shim uploads it (position * matrix).
using RowMatrix = std::array<double, 16>;

// The shim's fix-up from D3D's clip space to the backend's, applied after the projection, for a target of `width` x
// `height` pixels: `flip_y` where the backend keeps D3D's rows by turning y over (OpenGL; elsewhere its shader
// compiler turns y over on export: Vulkan), `homogeneous_depth` maps D3D's depth to [-1, 1], D3D9's half-pixel
// offset, the draw's depth bias, and `jitter` (pixels of the target in texture coordinates' directions).
RowMatrix ClipFixup(double width, double height, bool flip_y, bool homogeneous_depth, double depth_bias,
                    std::array<float, 2> jitter);
// The direction of the backend's vertex clip y in texture coordinates: 1 with flip_y, else -1 (fx_motion.sh ySign).
inline float ClipYSign(bool flip_y)
{
    return flip_y ? 1.0f : -1.0f;
}

// The matrix that takes a pixel's clip position as the scene drew it (world * view * proj, then the shim's clip
// fix-up with the jitter, `fix_jittered`) to the clip position the same point of the surface had in the previous
// frame (`previous_world` * `previous_view` * `previous_proj`, then the fix-up without the jitter, `fix`): the
// velocity programs' u_fxMotion (fx_motion.sh). A still surface has previous_world == world.
std::array<float, 16> MotionMatrix(const RowMatrix &world, const RowMatrix &view, const RowMatrix &proj,
                                   const RowMatrix &fix_jittered, const RowMatrix &previous_world,
                                   const RowMatrix &previous_view, const RowMatrix &previous_proj,
                                   const RowMatrix &fix);

} // namespace storm::fx
