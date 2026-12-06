$input v_uv
// The shown share of the sun shafts' source, first half (fs_fx_shaft_share.sc the second): column i of the grid over
// the source (u_fxShaftShare) sums the mask (fs_fx_shaft_mask.sc) down its rows: r the source as shown, b its shape
// alone.
// The taps sit on the mask's texel corners two texels apart, so their bilinear means cover every texel once with the
// same weight and a trunk sliding across the source changes the sums texel by texel. Taps off the screen are left out.
// Out: the two means in 16 bits each (fxPack16), r and b in rg and ba.
#include "fx_common.sh"

SAMPLER2D(s_fxScene, 0);     // the mask, bilinear
uniform vec4 u_fxShaftShare; // xy: the uv of the grid's first tap, z: the step between taps in u, w: the step in v
uniform vec4 u_fxShaftBlur;  // w: the taps along each side of the grid

void main()
{
    float count = u_fxShaftBlur.w;
    float column = floor(gl_FragCoord.x);
    vec2 sums = vec2_splat(0.0);
    if (column < count)
        for (int row = 0; row < 128; ++row)
        {
            if (float(row) >= count)
                break;
            vec2 uv = u_fxShaftShare.xy + vec2(column, float(row)) * u_fxShaftShare.zw;
            if (all(greaterThan(uv, vec2_splat(0.0))) && all(lessThan(uv, vec2_splat(1.0))))
                sums += texture2DLod(s_fxScene, uv, 0.0).rb;
        }
    sums /= max(count, 1.0);
    gl_FragColor = vec4(fxPack16(sums.x), fxPack16(sums.y));
}
