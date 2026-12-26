$input v_misc
// What a lamp's surface shines by its emission map where the scene does not hide it, in the share of the texel that is
// seen. u_surfaceHalo[0]: the scene's pixels per texel of the atlas, the pixel under its origin; [1]: the scene's size,
// how much of depth times w is no difference, the emission's strength.
#include "fx_common.sh"

SAMPLER2D(s_fxSurfaceEmission, 0); // encoded as the albedo
SAMPLER2D(s_fxSceneDepth, 1);
uniform vec4 u_surfaceHalo[2];

float seen(vec2 at, vec2 off, float depth, vec2 slope, float slack)
{
    vec2 pixel = floor(at + off * u_surfaceHalo[0].xy);
    if (any(lessThan(pixel, vec2_splat(0.0))) || any(greaterThanEqual(pixel, u_surfaceHalo[1].xy)))
        return 0.0;
    // The surface's own depth at that pixel's middle.
    float own = depth + dot(slope, pixel + 0.5 - at);
    return step(own, texelFetch(s_fxSceneDepth, ivec2(pixel), 0).r + slack);
}

void main()
{
    vec3 emission = texture2D(s_fxSurfaceEmission, v_misc.xy).rgb;
    float light = max(emission.r, max(emission.g, emission.b));
    light = min(light * light * u_surfaceHalo[1].w, 8.0);
    vec2 at = gl_FragCoord.xy * u_surfaceHalo[0].xy + u_surfaceHalo[0].zw;
    float depth = gl_FragCoord.z;
    // dFdy counts against gl_FragCoord.y on some backends: their quotient does not.
    vec2 slope = vec2(dFdx(depth), dFdy(depth) / dFdy(gl_FragCoord.y)) / u_surfaceHalo[0].xy;
    float slack = u_surfaceHalo[1].z / v_misc.z + 1e-6;
    float share = seen(at, vec2(-0.25, -0.25), depth, slope, slack) + seen(at, vec2(0.25, -0.25), depth, slope, slack)
                + seen(at, vec2(-0.25, 0.25), depth, slope, slack) + seen(at, vec2(0.25, 0.25), depth, slope, slack);
    gl_FragColor = vec4(vec2_splat(light * share * 0.25), 0.0, 0.0);
}
