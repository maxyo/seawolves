// The colour a draw that is not a material (the fixed-function family, the ports, effects, halos) writes into the
// scene picture (README "Light and exposure"). The renderer sets u_fxSceneOut.x to the scene's exposure while the
// target is the scene of a game lit by its hours, whose picture holds light times the exposure in the encoding the
// materials write; otherwise 0, and the colour is written as it is (another target, or a game whose picture holds its
// display colours). .y: 1 while a game's camera takes this frame's scene (the composite's FX_ACES): the scene and the
// reflections it reads then hold their light in the camera's range (fx_camera_range.sh), else in the tone curve's
// (fx_tonemap.sh). Also embedded in Effekseer's material shaders (effekseer/CMakeLists.txt): plain GLSL.
#ifndef FX_SCENE_OUT_SH
#define FX_SCENE_OUT_SH
#include "fx_tonemap.sh"

uniform vec4 u_fxSceneOut;

// Light times the exposure into the range of the scene's picture (before its gamma), and back.
vec3 fxSceneCompress(vec3 light)
{
    return u_fxSceneOut.y > 0.5 ? fxCompressCamera(light) : fxCompressHdr(light);
}
vec3 fxSceneExpand(vec3 held)
{
    return u_fxSceneOut.y > 0.5 ? fxExpandCamera(held) : fxExpandLdr(held);
}

// A colour in the tone curve's range (the device's fog, the sea's foam: gamma 2) as the scene's picture holds the same
// light, and back.
vec3 fxSceneFromTone(vec3 color)
{
    return u_fxSceneOut.y > 0.5 ? sqrt(clamp(fxCompressCamera(fxExpandLdr(color * color)), 0.0, 1.0)) : color;
}
vec3 fxSceneToTone(vec3 color)
{
    return u_fxSceneOut.y > 0.5 ? sqrt(clamp(fxCompressHdr(fxExpandCamera(color * color)), 0.0, 1.0)) : color;
}

// Light already times the exposure (a halo's).
vec3 fxSceneLight(vec3 light)
{
    vec3 c = max(light, vec3(0.0, 0.0, 0.0));
    return sqrt(clamp(u_fxSceneOut.x > 0.0 ? fxSceneCompress(c) : c, 0.0, 1.0));
}

// A display colour, gamma 2 like every colour of the picture: its light is its square.
vec3 fxSceneOut(vec3 color)
{
    if (u_fxSceneOut.x > 0.0)
        return sqrt(clamp(fxSceneCompress(color * color * u_fxSceneOut.x), 0.0, 1.0));
    return color;
}
#endif
