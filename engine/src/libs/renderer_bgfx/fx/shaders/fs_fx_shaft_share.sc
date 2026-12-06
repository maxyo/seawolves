$input v_uv
// The shown share of the sun shafts' source, second half: the columns of fs_fx_shaft_columns.sc summed, the source as
// shown over its shape, into one texel (fxPack16 in rg) that fs_fx_shaft_blur.sc reads. With none of the shape on the
// screen nothing is covered: 1.
#include "fx_common.sh"

SAMPLER2D(s_fxScene, 0);    // the columns, one texel each
uniform vec4 u_fxShaftBlur; // w: the columns in use (the first ones of the target)

void main()
{
    float count = u_fxShaftBlur.w;
    vec2 sums = vec2_splat(0.0);
    for (int column = 0; column < 128; ++column)
    {
        if (float(column) >= count)
            break;
        vec4 texel = texelFetch(s_fxScene, ivec2(column, 0), 0);
        sums += vec2(fxUnpack16(texel.rg), fxUnpack16(texel.ba));
    }
    float shown = sums.y > 0.0 ? clamp(sums.x / sums.y, 0.0, 1.0) : 1.0;
    gl_FragColor = vec4(fxPack16(shown), 0.0, 1.0);
}
