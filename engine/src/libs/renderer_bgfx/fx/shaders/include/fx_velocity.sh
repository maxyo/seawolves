// The motion vector of the pixel being drawn (fx_motion.sh), for the velocity target (fx/velocity.hpp): the camera's
// pass over the scene's depth and the moving draws' copies.
#ifndef FX_VELOCITY_SH
#define FX_VELOCITY_SH
#include "fx_motion.sh"

uniform mat4 u_fxMotion;
// [0] xy: 1 / the target's size, z: ySign, w: 1 where the window depth is [0, 1] of a [-1, 1] clip depth (OpenGL)
// [1] xy: the frame's jitter in texture coordinates
uniform vec4 u_fxMotionFrame[2];

vec4 fxVelocity(vec2 fragCoord, float windowZ)
{
    float clipZ = u_fxMotionFrame[0].w > 0.5 ? windowZ * 2.0 - 1.0 : windowZ;
    vec2 uv = fragCoord * u_fxMotionFrame[0].xy;
    return vec4(fxMotionUv(uv, clipZ, u_fxMotionFrame[0].z, u_fxMotionFrame[1].xy, u_fxMotion), 0.0, 0.0);
}
#endif
