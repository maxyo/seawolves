// The colour a draw that is not a material (the fixed-function family, the ports, effects, halos) writes into the
// scene picture (README "Light and exposure"). The renderer sets u_fxSceneOut.x to the scene's exposure while the
// target is the scene of a game lit by its hours, whose picture holds light times the exposure in the encoding the
// materials write; otherwise 0, and the colour is written as it is (another target, or a game whose picture holds its
// display colours). Also embedded in Effekseer's material shaders (effekseer/CMakeLists.txt): plain GLSL.
#ifndef FX_SCENE_OUT_SH
#define FX_SCENE_OUT_SH
#include "fx_tonemap.sh"

uniform vec4 u_fxSceneOut;

// Light already times the exposure (a halo's).
vec3 fxSceneLight(vec3 light)
{
    vec3 c = max(light, vec3(0.0, 0.0, 0.0));
    return sqrt(clamp(u_fxSceneOut.x > 0.0 ? fxCompressHdr(c) : c, 0.0, 1.0));
}

// A display colour, gamma 2 like every colour of the picture: its light is its square.
vec3 fxSceneOut(vec3 color)
{
    if (u_fxSceneOut.x > 0.0)
        return sqrt(clamp(fxCompressHdr(color * color * u_fxSceneOut.x), 0.0, 1.0));
    return color;
}
#endif
