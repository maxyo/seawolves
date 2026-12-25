$input a_position, a_texcoord0
$output v_misc
// A lamp's corona (fx::Halos): a_position clip xyz, a_texcoord0 the offset from its centre in shares of its reach and
// the clip w. v_misc: that offset, z the share of the lamp that the scene's depth does not hide, of 8 x 8 places over its
// body. u_haloSeen[0]: the body's middle and half size in pixels of the scene; [1]: the scene's size, the body's depth.
#include "fx_common.sh"

SAMPLER2D(s_fxSceneDepth, 0);
uniform vec4 u_haloSeen[2];

void main()
{
    float seen = 0.0;
    for (int i = 0; i < 64; ++i)
    {
        vec2 cell = vec2(float(i % 8), float(i / 8));
        vec2 pixel = floor(u_haloSeen[0].xy + u_haloSeen[0].zw * ((cell + 0.5) / 4.0 - 1.0));
        if (all(greaterThanEqual(pixel, vec2_splat(0.0))) && all(lessThan(pixel, u_haloSeen[1].xy)))
            seen += step(u_haloSeen[1].z, texelFetch(s_fxSceneDepth, ivec2(pixel), 0).r + 2e-7);
    }
    gl_Position = vec4(a_position, a_texcoord0.z);
    v_misc = vec4(a_texcoord0.xy, seen / 64.0, 0.0);
}
