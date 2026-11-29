// The colour an Effekseer draw writes into the scene picture: every Effekseer fragment shader ends here, efkbgfx's
// (patches/efkbgfx-storm.patch) and the materials' (src/effekseer/material_compiler.cpp). The rule is the engine's
// for every draw that is not a material (fx_scene_out.sh).
#ifndef EFK_SCENE_OUT_SH
#define EFK_SCENE_OUT_SH
#include "fx_scene_out.sh"

vec4 efkSceneOut(vec4 color)
{
    return vec4(fxSceneOut(color.rgb), color.a);
}
#endif
