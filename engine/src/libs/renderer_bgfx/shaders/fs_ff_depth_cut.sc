$input v_color0, v_color1, v_texcoord0, v_texcoord1, v_texcoord2, v_texcoord3, v_texcoord4, v_fog, v_normal, v_position, v_matDiffuse, v_matAmbient
// The depth pre-pass copy of an instanced draw of a game's material cut by its alpha (Device::submit_prepass,
// README "Depth pre-pass"): the alpha of fs_ff_pbr.sc and ff_finish.sh, so the copy covers the samples its colour draw
// covers and lays their depth; the colour is not written.
#include "storm_common.sh"
#include "fx_common.sh"
#include "fx_coverage.sh"

SAMPLER2D(s_tex0, 0);
// [0] xy the texture's size, z 1 = alpha to coverage, else the test alone, w the test's reference; [1] the texture
// coordinates' scale and offset; [2] x the lookup's mip bias, y 1 = the texture's alpha is the surface's (else 1).
uniform vec4 u_fxCut[3];

void main()
{
    vec2 uv = v_texcoord0.xy * u_fxCut[1].xy + u_fxCut[1].zw;
    float alpha;
    if (u_fxCut[2].x != 0.0)
        alpha = texture2DBias(s_tex0, uv, u_fxCut[2].x).a;
    else
        alpha = texture2D(s_tex0, uv).a;
    alpha = mix(1.0, alpha, u_fxCut[2].y) * v_color0.a;
    float code = v_color1.a;
    float noise = fxNoise(gl_FragCoord.xy);
    if (code < 1.5 ? noise >= code : noise < code - 2.0)
        alpha = 0.0;
    float covered = fxCoverageAlpha(alpha, u_fxCut[0].w, v_texcoord0.xy, u_fxCut[0].xy);
    if (u_fxCut[0].z < 0.5)
    {
        if (alpha < u_fxCut[0].w)
            discard;
        covered = 1.0;
    }
    gl_FragColor = vec4(0.0, 0.0, 0.0, covered);
}
