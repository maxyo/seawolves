$input v_uv
// The source of the sun's or moon's shafts: the light the sky was drawn with, near the light. The sky as drawn
// (PostChain::CaptureSky, before any world draw) holds the disc, its halo and whatever clouds cover them, so a cloud
// over the light gives no source and the gaps between clouds do; its luminance in the scene's light (fxExpandLdr, at
// most 3) is kept over 3 to fit the mask. Only the sky within a few source radii of the light counts: e^(-2 r^2) fading
// out by r^2 = 4, r the angle to the light over the radius (r^2 = 2 (1 - cos) / radius^2). Open sky is what the
// finished scene left as the sky was drawn: every world draw comes after the sky, so whatever stands in front of it,
// with or without depth, opaque or blended, changed the pixel. Near a light the sky is the brightest thing on the
// screen and what covers it darkens it; a glow sprite drawn over it only brightens it and keeps it open. Drawn at a
// fraction of the scene's size: r the source, g the open share of the texel (fs_fx_shaft_blur.sc).
#include "fx_common.sh"
#include "fx_tonemap.sh"

SAMPLER2D(s_fxScene, 0);    // the finished scene, gamma encoded
SAMPLER2D(s_fxShaftSky, 1); // the scene right after the sky was drawn, at this pass's size
uniform vec4 u_fxShaftLight;    // xyz: towards the light, view space; w: the source radius (radians)
// x: 1 / projection[0][0], y: 1 / projection[1][1]; the scene's rows run top-down on every backend (D3D's order);
// zw: a quarter of a mask texel in the scene's uv
uniform vec4 u_fxShaftView;
uniform vec4 u_fxShaftUp;    // xyz: the world's up in view space

// How open the sky is at `uv`: 1 where the scene is as bright as the sky drawn there, 0 where it is a sixth darker.
float fxOpenSky(vec2 uv)
{
    vec3 luma = vec3(0.2126, 0.7152, 0.0722);
    float sky = dot(texture2D(s_fxShaftSky, uv).rgb, luma);
    float scene = dot(texture2D(s_fxScene, uv).rgb, luma);
    return smoothstep(0.83, 0.97, scene / max(sky, 1.0 / 255.0));
}

void main()
{
    // The share of the scene's texels under this one that are open sky: a rope or a leaf thinner than a mask texel
    // takes its part of the source, and so does a gap between leaves; one tap would keep or drop either whole.
    vec2 quarter = u_fxShaftView.zw;
    float sky = 0.25 * (fxOpenSky(v_uv + vec2(-quarter.x, -quarter.y)) + fxOpenSky(v_uv + vec2(quarter.x, -quarter.y)) +
                        fxOpenSky(v_uv + vec2(-quarter.x, quarter.y)) + fxOpenSky(v_uv + vec2(quarter.x, quarter.y)));
    vec3 direction = normalize(vec3((v_uv.x * 2.0 - 1.0) * u_fxShaftView.x, (1.0 - v_uv.y * 2.0) * u_fxShaftView.y, 1.0));
    float r2 = max(2.0 * (1.0 - dot(direction, u_fxShaftLight.xyz)), 0.0) / max(u_fxShaftLight.w * u_fxShaftLight.w, 1e-6);
    if (sky <= 0.0 || dot(u_fxShaftUp.xyz, direction) <= 0.0 || r2 >= 4.0)
    {
        gl_FragColor = vec4(0.0, sky, 0.0, 1.0);
        return;
    }
    float shape = exp(-2.0 * r2) * (1.0 - smoothstep(1.0, 4.0, r2));
    float drawn = dot(fxExpandLdr(fxDecode(texture2D(s_fxShaftSky, v_uv).rgb)), vec3(0.2126, 0.7152, 0.0722)) / 3.0;
    gl_FragColor = vec4(sky * shape * clamp(drawn, 0.0, 1.0), sky, 0.0, 1.0);
}
