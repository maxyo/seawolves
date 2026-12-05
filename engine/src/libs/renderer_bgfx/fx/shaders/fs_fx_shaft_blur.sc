$input v_uv
// The light shafts: the bright mask smeared towards the light's place on the screen. A ray of `samples` taps over
// `length` of the way to the light, each tap's weight e^(-falloff t) of the one at the pixel (t its share of the way),
// started at a per-pixel offset (fxNoise) so that the steps do not band; the sum over the weights times the source's
// intensity, faded in over the first near_fade metres of the scene's depth. Stored as the root of an eighth of the
// light: the composite squares it back.
// Only what the occluders make of the source is drawn: the same ray over the source's shape (fxIdealSource, a sky at
// full light with nothing in front of it) times the share `c` of that the drawn sky gives is the even glow the sky's
// own halo already holds, and what the ray gathers above it, over 1 - c, are the rays through the gaps between clouds;
// an evenly lit source and a covered one draw no glow over the sky. Over palms, rigging and land in front of the sky the gathered light shows whole, by
// the open share of the sky fs_fx_shaft_mask.sc found at the pixel (its g).
#include "fx_common.sh"

SAMPLER2D(s_fxScene, 0);      // fs_fx_shaft_mask.sc: r the source, g the open share of the sky
SAMPLER2D(s_fxSceneDepth, 1); // for the fade near the camera
uniform vec4 u_fxShafts;     // xy: the light in uv, z: intensity, w: length
uniform vec4 u_fxShaftBlur;  // x: falloff, y: samples (16..96), z: near fade (m), w: unused
uniform vec4 u_fxShaftDepth; // view depth = x / (depth - y)
uniform vec4 u_fxShaftLight; // xyz: towards the light, view space; w: the source radius (radians)
uniform vec4 u_fxShaftView;  // x: 1 / projection[0][0], y: 1 / projection[1][1] (fs_fx_shaft_mask.sc)

// The source's shape (fs_fx_shaft_mask.sc) at `uv`: the source of a sky at full light with nothing in front of it.
float fxIdealSource(vec2 uv)
{
    vec3 direction = normalize(vec3((uv.x * 2.0 - 1.0) * u_fxShaftView.x, (1.0 - uv.y * 2.0) * u_fxShaftView.y, 1.0));
    float r2 = max(2.0 * (1.0 - dot(direction, u_fxShaftLight.xyz)), 0.0) / max(u_fxShaftLight.w * u_fxShaftLight.w, 1e-6);
    return exp(-2.0 * r2) * (1.0 - smoothstep(1.0, 4.0, r2));
}

// The share of the source's shape the sky gives: the mask over the shape at the light and on two rings of six taps 0.6
// and 1.2 radii out.
float fxShownShare()
{
    vec2 reach = vec2(u_fxShaftLight.w / u_fxShaftView.x, u_fxShaftLight.w / u_fxShaftView.y);
    float shown = texture2DLod(s_fxScene, u_fxShafts.xy, 0.0).r;
    float ideal = fxIdealSource(u_fxShafts.xy);
    for (int i = 0; i < 12; ++i)
    {
        float angle = float(i) * 1.0471976 + (i < 6 ? 0.0 : 0.5235988);
        vec2 uv = u_fxShafts.xy + vec2(cos(angle), sin(angle)) * reach * (i < 6 ? 0.6 : 1.2);
        if (all(greaterThan(uv, vec2_splat(0.0))) && all(lessThan(uv, vec2_splat(1.0))))
            shown += texture2DLod(s_fxScene, uv, 0.0).r;
        ideal += fxIdealSource(uv);
    }
    return clamp(shown / max(ideal, 1e-4), 0.0, 1.0);
}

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
    float clear = 0.0;
    float total = 0.0;
    for (int i = 0; i < 96; ++i)
    {
        if (float(i) >= taps)
            break;
        if (all(greaterThan(uv, vec2_splat(0.0))) && all(lessThan(uv, vec2_splat(1.0))))
        {
            gathered += weight * texture2DLod(s_fxScene, uv, 0.0).r;
            clear += weight * fxIdealSource(uv);
        }
        total += weight;
        weight *= ratio;
        uv += stride;
    }
    // Over the sky the even glow is taken out (the rays between the clouds stay); over what stands in front of the
    // sky all the gathered light shows: its silhouette's rays.
    float open = texture2D(s_fxScene, v_uv).g;
    float shown = fxShownShare();
    float rays = mix(gathered, max(gathered - shown * clear, 0.0) / max(1.0 - shown, 0.1), open);
    float light = u_fxShafts.z * rays / max(total, 1e-4);
    float depth = texture2D(s_fxSceneDepth, v_uv).r;
    if (u_fxShaftBlur.z > 0.0 && depth < 1.0)
        light *= smoothstep(0.0, u_fxShaftBlur.z, u_fxShaftDepth.x / (depth - u_fxShaftDepth.y));
    gl_FragColor = vec4(sqrt(clamp(0.125 * light, 0.0, 1.0)), 0.0, 0.0, 1.0);
}
