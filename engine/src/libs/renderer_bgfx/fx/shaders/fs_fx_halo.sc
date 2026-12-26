$input v_misc
// A lamp's soft corona: two Gaussians (fx::HaloShape), a core x e^(-y r^2) and a wide lobe z e^(-w r^2) of u_haloShape,
// r in shares of its reach, where it has faded to nothing. u_halo.rgb: its colour, linear light of the shown picture
// (fs_fx_composite.sc lays it over that). v_misc.z: how much of the lamp is seen.
#include "fx_common.sh"

uniform vec4 u_halo;
uniform vec4 u_haloShape;

void main()
{
    float r2 = dot(v_misc.xy, v_misc.xy);
    float glow = u_haloShape.x * exp(-u_haloShape.y * r2) + u_haloShape.z * exp(-u_haloShape.w * r2);
    glow *= v_misc.z * (1.0 - smoothstep(0.6, 1.0, sqrt(r2)));
    gl_FragColor = vec4(clamp(u_halo.rgb * glow, 0.0, 1.0), 0.0);
}
