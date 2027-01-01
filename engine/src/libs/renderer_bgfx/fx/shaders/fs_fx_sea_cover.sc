$input v_uv
// The cover of what lies under the sea (fx::SeaDepth::Cover): the near plane's depth stays where the scene's nearest
// surface is over the waves, at the pixel and round it (the water there blends its neighbours); elsewhere nothing.
#include "fx_common.sh"

SAMPLER2D(s_fxSceneDepth, 1);
// [0], [1]: two planes over (u, v, depth, 1), both >= 0 under the waves; [2].xy: the step round a pixel
uniform vec4 u_fxCover[3];

float fxUnder(vec2 uv)
{
    vec4 at = vec4(uv, texture2D(s_fxSceneDepth, uv).r, 1.0);
    return min(dot(u_fxCover[0], at), dot(u_fxCover[1], at));
}

void main()
{
    vec2 s = u_fxCover[2].xy;
    float under = max(max(fxUnder(v_uv + s), fxUnder(v_uv - s)),
                      max(fxUnder(v_uv + vec2(s.x, -s.y)), fxUnder(v_uv + vec2(-s.x, s.y))));
    if (max(under, fxUnder(v_uv)) >= 0.0)
        discard;
    gl_FragColor = vec4_splat(0.0);
}
