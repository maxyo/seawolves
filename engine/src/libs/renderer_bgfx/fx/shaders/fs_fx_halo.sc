$input v_misc
// A lamp's soft corona as Caribbean Legend's engine shapes it (its fonar_optics.frag, the one without an emission
// mask): a core e^(-3 r^2) and a wide faint lobe 0.16 e^(-r^2 / 2), r in coronas' radii. u_halo.rgb: its light,
// linear at the scene's exposure. The picture holds the square root of linear light (fx_scene_out.sh): over the dark
// around a lamp adding the root is adding the light.
#include "fx_common.sh"
#include "fx_scene_out.sh"

uniform vec4 u_halo;

void main()
{
    float r2 = dot(v_misc.xy, v_misc.xy);
    float amount = exp(-3.0 * r2) + 0.16 * exp(-0.5 * r2);
    gl_FragColor = vec4(fxSceneLight(u_halo.rgb * amount), 0.0);
}
