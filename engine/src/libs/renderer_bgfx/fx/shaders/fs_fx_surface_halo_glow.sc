$input v_misc
// The glow of a lamp's shining surface over its place: v_misc.xy its tile. u_surfaceHalo[0].rgb: its colour, linear light
// of the shown picture; [1]: the middles of the tile's outer texels. The surface itself shines already: no glow over it.
#include "fx_common.sh"

SAMPLER2D(s_fxShining, 0);
SAMPLER2D(s_fxShiningBlurred, 1);
uniform vec4 u_surfaceHalo[2];

void main()
{
    vec2 uv = clamp(v_misc.xy, u_surfaceHalo[1].xy, u_surfaceHalo[1].zw);
    float glow = dot(texture2DLod(s_fxShiningBlurred, uv, 0.0).rg, vec2(0.85, 0.22));
    glow *= 1.0 - clamp(texture2DLod(s_fxShining, uv, 0.0).r, 0.0, 1.0);
    gl_FragColor = vec4(clamp(u_surfaceHalo[0].rgb * glow, 0.0, 1.0), 0.0);
}
