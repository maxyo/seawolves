// The colour an Effekseer draw writes into the scene picture: every Effekseer fragment shader ends here, efkbgfx's
// (patches/efkbgfx-storm.patch) and the materials' (src/effekseer/material_compiler.cpp). Caribbean Legend
// draws its effects into its linear half-float scene without Effekseer's gamma handling (it never sets
// MaintainGammaColorInLinearColorSpace): an effect's colour is light, which the scene's exposure scales as any other
// (fx_scene_out.sh); in another target, or a game whose picture holds display colours, it is written as it is.
#ifndef EFK_SCENE_OUT_SH
#define EFK_SCENE_OUT_SH
#include "fx_scene_out.sh"

vec4 efkSceneOut(vec4 color)
{
    if (u_fxSceneOut.x > 0.0)
        return fxSceneAdded(vec4(fxSceneLight(color.rgb * u_fxSceneOut.x), color.a));
    return color;
}
#endif
