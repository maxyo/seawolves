// The colour a draw that is not a material (the fixed-function family, the ports, effects, halos) writes into the
// scene picture (README "Light and exposure"). The renderer sets u_fxSceneOut.x to the scene's exposure while the
// target is the scene of a game lit by its hours, whose picture holds light times the exposure in the encoding the
// materials write; otherwise 0, and the colour is written as it is (another target, or a game whose picture holds its
// display colours). .y: 1 while a game's camera takes this frame's scene (the composite's FX_ACES): the scene and the
// reflections it reads then hold their light in the camera's range (fx_camera_range.sh), else in the tone curve's
// (fx_tonemap.sh). .z: 1 for a draw that adds its colour times its alpha to a scene in the camera's range, where an
// addition is a screen (fxSceneAdded). Also embedded in Effekseer's material shaders (effekseer/CMakeLists.txt): plain GLSL.
#ifndef FX_SCENE_OUT_SH
#define FX_SCENE_OUT_SH
#include "fx_tonemap.sh"

uniform vec4 u_fxSceneOut;

// Light times the exposure into the range of the scene's picture (before its gamma), and back.
vec3 fxSceneCompress(vec3 light)
{
    if (u_fxSceneOut.y > 0.5)
        return fxCompressCamera(light);
    vec3 held = fxCompressHdr(light);
    // A coloured light past the range keeps its hue: cut by the channel, a flame is yellow-green. A game whose picture
    // holds display colours (x: 0) keeps the plain cut.
    float peak = max(held.r, max(held.g, held.b));
    return u_fxSceneOut.x > 0.0 && peak > 1.0 ? held * (1.0 / peak) : held;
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

// The finished colour of a draw as the blend takes it. The camera's range is not a sum: near white one step of the
// picture is a great deal of light, and a plain addition reaches white in one channel before the others, a warm glow
// over a lit wall yellow. A draw that adds to such a scene is blended as a screen instead (ONE, INV_SRC_COLOR: what is
// there gives way as it nears white), which leaves no factor for the alpha: it is taken here.
vec4 fxSceneAdded(vec4 color)
{
    return vec4(color.rgb * mix(1.0, color.a, u_fxSceneOut.z), color.a);
}
#endif
