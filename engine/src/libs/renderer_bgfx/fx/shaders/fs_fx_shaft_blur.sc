$input v_uv
// The light shafts: the bright mask smeared towards the light's place on the screen. A ray of `samples` taps over
// `length` of the way to the light, each tap's weight e^(-falloff t) of the one at the pixel (t its share of the way),
// started at a per-pixel offset (fxNoise) so that the steps do not band; the sum over the weights times the source's
// intensity, faded in over the first near_fade metres of the scene's depth. Stored as the root of an eighth of the
// light: the composite squares it back.
#include "fx_common.sh"

SAMPLER2D(s_fxScene, 0);
SAMPLER2D(s_fxSceneDepth, 1);
uniform vec4 u_fxShafts;     // xy: the light in uv, z: intensity, w: length
uniform vec4 u_fxShaftBlur;  // x: falloff, y: samples (16..96), z: near fade (m), w: unused
uniform vec4 u_fxShaftDepth; // view depth = x / (depth - y)

void main()
{
    float taps = floor(clamp(u_fxShaftBlur.y, 16.0, 96.0));
    vec2 stride = (u_fxShafts.xy - v_uv) * (u_fxShafts.w / taps);
    float offset = fxNoise(gl_FragCoord.xy);
    // The weights fall by a constant ratio from tap to tap.
    float ratio = exp(-u_fxShaftBlur.x / taps);
    float weight = exp(-u_fxShaftBlur.x * offset / taps);
    vec2 uv = v_uv + stride * offset;
    float gathered = 0.0;
    float total = 0.0;
    for (int i = 0; i < 96; ++i)
    {
        if (float(i) >= taps)
            break;
        if (all(greaterThan(uv, vec2_splat(0.0))) && all(lessThan(uv, vec2_splat(1.0))))
            gathered += weight * texture2DLod(s_fxScene, uv, 0.0).r;
        total += weight;
        weight *= ratio;
        uv += stride;
    }
    float light = u_fxShafts.z * gathered / max(total, 1e-4);
    float depth = texture2D(s_fxSceneDepth, v_uv).r;
    if (u_fxShaftBlur.z > 0.0 && depth < 1.0)
        light *= smoothstep(0.0, u_fxShaftBlur.z, u_fxShaftDepth.x / (depth - u_fxShaftDepth.y));
    gl_FragColor = vec4(sqrt(clamp(0.125 * light, 0.0, 1.0)), 0.0, 0.0, 1.0);
}
