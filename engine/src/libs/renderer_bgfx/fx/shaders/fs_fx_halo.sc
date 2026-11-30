$input v_misc
// A lamp's soft corona (a lamp without an emission mask): two Gaussians, a bright core e^(-3 r^2) and a faint wide
// lobe 0.16 e^(-r^2 / 2), r in coronas' radii (the corona of the hour-lit games' lamps). u_halo.rgb: its light,
// linear at the scene's exposure. The picture holds the square root of linear light (fx_scene_out.sh): over the dark
// around a lamp adding the root is adding the light.
#include "fx_common.sh"
#include "fx_scene_out.sh"

uniform vec4 u_halo;

void main()
{
    float wide = exp(-0.5 * dot(v_misc.xy, v_misc.xy));
    // e^(-3 r^2) is the wide lobe to the sixth power.
    float core = wide * wide * wide;
    gl_FragColor = vec4(fxSceneLight(u_halo.rgb * (core * core + 0.16 * wide)), 0.0);
}
