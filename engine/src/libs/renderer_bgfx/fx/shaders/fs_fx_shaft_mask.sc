$input v_uv
// The source of the sun's or moon's shafts: the sky (the cleared depth) above the horizon within a few source radii of
// the light, e^(-2 r^2) fading out by r^2 = 4, r the angle to the light over the radius (r^2 = 2 (1 - cos) / radius^2),
// where the sky is at least `threshold` as bright as at the light (clouds over the source give none). Drawn at a
// fraction of the scene's size.
#include "fx_common.sh"

SAMPLER2D(s_fxScene, 0);
SAMPLER2D(s_fxSceneDepth, 1);
uniform vec4 u_fxShaftLight; // xyz: towards the light, view space; w: the source radius (radians)
uniform vec4 u_fxShaftUp;    // xyz: up, view space; w: 1 when the scene's rows run bottom-up (GL)
uniform vec4 u_fxShaftView;  // x: 1 / projection[0][0], y: 1 / projection[1][1], z: threshold
uniform vec4 u_fxShafts;     // xy: the light in uv

float skyLight(vec2 uv)
{
    return fxLuma(fxDecode(texture2DLod(s_fxScene, uv, 0.0).rgb));
}

void main()
{
    if (texture2D(s_fxSceneDepth, v_uv).r < 1.0)
    {
        gl_FragColor = vec4_splat(0.0);
        return;
    }
    float row = u_fxShaftUp.w > 0.5 ? 1.0 - v_uv.y : v_uv.y;
    vec3 direction = normalize(vec3((v_uv.x * 2.0 - 1.0) * u_fxShaftView.x, (1.0 - row * 2.0) * u_fxShaftView.y, 1.0));
    float r2 = max(2.0 * (1.0 - dot(direction, u_fxShaftLight.xyz)), 0.0) / max(u_fxShaftLight.w * u_fxShaftLight.w, 1e-6);
    if (dot(direction, u_fxShaftUp.xyz) <= 0.0 || r2 >= 4.0)
    {
        gl_FragColor = vec4_splat(0.0);
        return;
    }
    // The sky's light at the source: the brightest of five taps half a radius apart, so that one occluder over the
    // light's own place does not lower it.
    vec2 reach = vec2(0.25 * u_fxShaftLight.w / u_fxShaftView.x, 0.25 * u_fxShaftLight.w / u_fxShaftView.y);
    float at_light = max(max(skyLight(u_fxShafts.xy), skyLight(u_fxShafts.xy + vec2(reach.x, 0.0))),
                         max(max(skyLight(u_fxShafts.xy - vec2(reach.x, 0.0)), skyLight(u_fxShafts.xy + vec2(0.0, reach.y))),
                             skyLight(u_fxShafts.xy - vec2(0.0, reach.y))));
    at_light = max(at_light, 1e-4);
    float clear = smoothstep(u_fxShaftView.z * at_light, at_light, skyLight(v_uv));
    gl_FragColor = vec4(exp(-2.0 * r2) * (1.0 - smoothstep(1.0, 4.0, r2)) * clear, 0.0, 0.0, 1.0);
}
