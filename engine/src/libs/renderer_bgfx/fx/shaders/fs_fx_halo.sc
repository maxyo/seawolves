$input v_misc
// A lamp's soft corona: two Gaussians (fx::HaloShape), a core x e^(-y r^2) and a wide lobe z e^(-r^2 / 2) of
// u_haloShape, r in the wide lobe's deviations. u_halo.rgb: its light, linear at the scene's exposure. The picture
// holds the square root of linear light (fx_scene_out.sh): over the dark around a lamp adding the root is adding the
// light.
#include "fx_common.sh"
#include "fx_scene_out.sh"

uniform vec4 u_halo;
uniform vec4 u_haloShape;

void main()
{
    float r2 = dot(v_misc.xy, v_misc.xy);
    float glow = u_haloShape.x * exp(-u_haloShape.y * r2) + u_haloShape.z * exp(-0.5 * r2);
    gl_FragColor = vec4(fxSceneLight(u_halo.rgb * glow), 0.0);
}
