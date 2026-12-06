$input v_uv
// The light shafts: the bright mask smeared towards the light's place on the screen. A ray of `samples` taps over
// `length` of the way to the light, each tap's weight e^(-falloff t) of the one at the pixel (t its share of the way),
// started at a per-pixel offset (fxNoise) so that the steps do not band; the sum over the weights times the source's
// intensity, faded in over the first near_fade metres of the scene's depth. Stored as the root of an eighth of the
// light: the composite squares it back.
// Only what the occluders make of the source is drawn over the sky: the same ray over the source's shape
// (fxIdealSource, a clear sky with nothing in front of it) times the share `c` of the source that is shown is an even
// glow, and what the ray gathers above it are the rays through the gaps. `c` is the mask's sum over the source's box
// in this frame (fs_fx_shaft_columns.sc, fs_fx_shaft_share.sc), so it follows a leaf or a trunk crossing the source
// texel by texel; the rays grow from nothing with the covered share 1 - c and reach their full strength once
// kFullRaysCover of the source is covered. A clear light and a covered one draw no glow over the sky. Over palms,
// rigging and land in front of the sky the gathered light shows whole, by the open share of the sky
// fs_fx_shaft_mask.sc found at the pixel (its g).
#include "fx_common.sh"

SAMPLER2D(s_fxScene, 0);      // fs_fx_shaft_mask.sc: r the source, g the open share of the sky
SAMPLER2D(s_fxSceneDepth, 1); // for the fade near the camera
SAMPLER2D(s_fxShaftShare, 2); // fs_fx_shaft_share.sc: the shown share of the source (fxPack16 in rg)
uniform vec4 u_fxShafts;     // xy: the light in uv, z: intensity, w: length
uniform vec4 u_fxShaftBlur;  // x: falloff, y: samples (16..96), z: near fade (m)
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

// The covered share of the source at which the rays over the sky reach their full strength: below it they grow
// smoothly from zero, so a thin thing at the edge of the source draws faint rays, not the whole fan at once.
#define kFullRaysCover 0.1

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
    float shown = fxUnpack16(texelFetch(s_fxShaftShare, ivec2(0, 0), 0).rg);
    // The rays over the sky are k (2 - k) of their full strength (the excess over the covered share), k = cover /
    // kFullRaysCover up to 1: from nothing at a clear light, with no step and no kink where they reach it.
    float cover = 1.0 - shown;
    float ramp = min(cover / kFullRaysCover, 1.0);
    float rays = mix(gathered, max(gathered - shown * clear, 0.0) * (2.0 - ramp) / max(cover, kFullRaysCover), open);
    float light = u_fxShafts.z * rays / max(total, 1e-4);
    float depth = texture2D(s_fxSceneDepth, v_uv).r;
    if (u_fxShaftBlur.z > 0.0 && depth < 1.0)
        light *= smoothstep(0.0, u_fxShaftBlur.z, u_fxShaftDepth.x / (depth - u_fxShaftDepth.y));
    gl_FragColor = vec4(sqrt(clamp(0.125 * light, 0.0, 1.0)), 0.0, 0.0, 1.0);
}
