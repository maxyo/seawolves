$input v_misc
// One axis of the blur of a lamp's tile: red by the glow's core, green by its wide lobe. u_surfaceBlur[0]: a texel along
// the axis, 1 / (2 deviation^2) of the two; [1]: the middles of the tile's outer texels, past which nothing shines.
#include "fx_common.sh"

SAMPLER2D(s_fxShining, 0);
uniform vec4 u_surfaceBlur[2];

vec2 shining(vec2 uv)
{
    return texture2DLod(s_fxShining, clamp(uv, u_surfaceBlur[1].xy, u_surfaceBlur[1].zw), 0.0).rg;
}

void main()
{
    vec2 rate = u_surfaceBlur[0].zw;
    vec2 total = vec2_splat(1.0);
    vec2 sum = shining(v_misc.xy);
    // Two texels a reading, up to 32 of them each way: 3.5 deviations of the widest a tile has.
    for (int i = 0; i < 16; ++i)
    {
        float near = float(i) * 2.0 + 1.0;
        vec2 a = exp(-rate * near * near), b = exp(-rate * (near + 1.0) * (near + 1.0));
        vec2 weight = a + b;
        if (weight.y < 0.001)
            break;
        vec2 off = u_surfaceBlur[0].xy * (near + b.y / weight.y);
        sum += weight * (shining(v_misc.xy + off) + shining(v_misc.xy - off));
        total += 2.0 * weight;
    }
    gl_FragColor = vec4(sum / total, 0.0, 0.0);
}
