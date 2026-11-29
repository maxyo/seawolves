$input v_uv
// The shafts as Caribbean Legend's engine draws them (its light_shafts.frag and light_shafts.h): the source mask
// smeared towards the light's place on screen, `samples` taps over `length` of the way weighted e^(-falloff t) and
// normalised, times the source's intensity; then faded in over the first near_fade metres of the scene's depth.
// Stored as the root of an eighth of the light (the composite squares it back).
#include "fx_common.sh"

SAMPLER2D(s_fxScene, 0);
SAMPLER2D(s_fxSceneDepth, 1);
uniform vec4 u_fxShafts;     // xy: the light in uv, z: intensity, w: length
uniform vec4 u_fxShaftBlur;  // x: falloff, y: samples (16..96), z: near fade (m), w: unused
uniform vec4 u_fxShaftDepth; // view depth = x / (depth - y)

void main()
{
    int samples = int(clamp(u_fxShaftBlur.y, 16.0, 96.0));
    vec2 delta = (u_fxShafts.xy - v_uv) * u_fxShafts.w;
    float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float sum = 0.0;
    float weights = 0.0;
    for (int i = 0; i < 96; ++i)
    {
        if (i >= samples)
            break;
        float t = (float(i) + jitter) / float(samples);
        vec2 uv = v_uv + delta * t;
        float weight = exp(-u_fxShaftBlur.x * t);
        weights += weight;
        if (uv.x > 0.0 && uv.y > 0.0 && uv.x < 1.0 && uv.y < 1.0)
            sum += texture2DLod(s_fxScene, uv, 0.0).r * weight;
    }
    float shafts = sum / max(weights, 1e-4) * u_fxShafts.z;
    float depth = texture2D(s_fxSceneDepth, v_uv).r;
    if (depth < 1.0 && u_fxShaftBlur.z > 0.0)
        shafts *= smoothstep(0.0, u_fxShaftBlur.z, u_fxShaftDepth.x / (depth - u_fxShaftDepth.y));
    gl_FragColor = vec4(sqrt(clamp(shafts * 0.125, 0.0, 1.0)), 0.0, 0.0, 1.0);
}
