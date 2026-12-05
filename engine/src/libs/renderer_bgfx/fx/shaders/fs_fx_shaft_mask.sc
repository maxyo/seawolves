$input v_uv
// The source of the sun's or moon's shafts: the open sky above the horizon within a few source radii of the light,
// e^(-2 r^2) fading out by r^2 = 4, r the angle to the light over the radius (r^2 = 2 (1 - cos) / radius^2), times the
// light the sky's cloud layers let through along the direction (the cubes' opacity the sky was drawn with this frame,
// fx::Sky::BindCloudCover): a cloud over the light gives no source, the gaps between clouds do. Open sky is what the
// finished scene left as the sky was drawn (PostChain::CaptureSky): every world draw comes after the sky, so whatever
// stands in front of it, with or without depth, opaque or blended, changed the pixel. Near a light the sky is the
// brightest thing on the screen and what covers it darkens it; a glow sprite drawn over it only brightens it and keeps
// it open. Drawn at a fraction of the scene's size: r the source, g the open share of the texel (fs_fx_shaft_blur.sc).
#include "fx_common.sh"
#include "fx_cloud_layers.sh"

SAMPLER2D(s_fxScene, 0);    // the finished scene, gamma encoded
SAMPLER2D(s_fxShaftSky, 1); // the scene right after the sky was drawn, at this pass's size
// The cloud layers' cubes as the sky has them (fs_fx_sky.sc, its sampler names; fx::kShaftCloudStage on): the
// opacity in alpha; the generated layers' cubes before they were made anew, faded out from.
SAMPLERCUBE(s_fxCloudUpperA, 2);
SAMPLERCUBE(s_fxCloudBaseA, 3);
SAMPLERCUBE(s_fxCloudRainA, 4);
SAMPLERCUBE(s_fxCloudOldUpperA, 5);
SAMPLERCUBE(s_fxCloudOldBaseA, 6);
SAMPLERCUBE(s_fxCloudOldRainA, 7);
uniform vec4 u_fxShaftLight;    // xyz: towards the light, view space; w: the source radius (radians)
// x: 1 / projection[0][0], y: 1 / projection[1][1]; the scene's rows run top-down on every backend (D3D's order);
// zw: a quarter of a mask texel in the scene's uv
uniform vec4 u_fxShaftView;
uniform vec4 u_fxShaftWorld[3]; // xyz: the view -> world rotation's rows (row 1: up in view space)
// fx::Sky::BindCloudCover:
// [0..2] the upper, base and rain layers: xy the cosine and sine of its turn, z where its opacity begins in the
//        alpha, w its opacity per unit of alpha past that (0: no layer)
// [3..5] the same layers: xy the drift of their cubes, zw of the cubes they fade in from (fs_fx_sky.sc u_fxSky[33..36])
// [6] xyz the share of each layer's new cubes, w how much of the base and upper layers shows
// [7] x the rain clouds' cover, y 1: the rain layer fades in evenly (no noise reveal)
uniform vec4 u_fxCloudCover[8];

// A layer's opacity from its cubes' alpha, the new cubes' over the old ones' by their share, cut as the sky cuts it.
float fxLayerOpacity(vec4 layer, float share, float alpha, float oldAlpha)
{
    float a = share < 1.0 ? mix(oldAlpha, alpha, share) : alpha;
    return clamp((a - layer.z) * layer.w, 0.0, 1.0);
}

// The share of the light along the world direction `dir` the cloud layers let through, as fs_fx_sky.sc fxClouds
// composes them: the rain layer by its reveal in front of the base over the upper, those two by how much they show.
float fxCloudTransmission(vec3 dir)
{
    vec4 fade = u_fxCloudCover[6];
    float through = 1.0;
    float cover = clamp(u_fxCloudCover[7].x, 0.0, 1.0);
    vec4 rain = u_fxCloudCover[2];
    if (cover > 0.0 && rain.w > 0.0)
    {
        vec3 turned = fxTurnLayer(dir, rain.xy);
        vec3 local = fxDrift(turned, u_fxCloudCover[5].xy);
        vec3 old = fxDrift(turned, u_fxCloudCover[5].zw);
        float reveal = u_fxCloudCover[7].y > 0.0 ? cover : fxRainReveal(local, cover);
        if (fade.z < 1.0 && u_fxCloudCover[7].y <= 0.0)
            reveal = mix(fxRainReveal(old, cover), reveal, fade.z);
        float alpha = textureCubeLod(s_fxCloudRainA, local, 0.0).a;
        float oldAlpha = fade.z < 1.0 ? textureCubeLod(s_fxCloudOldRainA, old, 0.0).a : alpha;
        through = 1.0 - fxLayerOpacity(rain, fade.z, alpha, oldAlpha) * reveal;
    }
    float shown = clamp(fade.w, 0.0, 1.0);
    if (shown <= 0.0 || through <= 0.0)
        return through;
    float layers = 1.0;
    for (int i = 0; i < 2; ++i)
    {
        vec4 layer = u_fxCloudCover[i];
        if (layer.w <= 0.0)
            continue;
        vec4 drift = u_fxCloudCover[3 + i];
        float share = i == 0 ? fade.x : fade.y;
        vec3 turned = fxTurnLayer(dir, layer.xy);
        vec3 local = fxDrift(turned, drift.xy);
        vec3 old = fxDrift(turned, drift.zw);
        float alpha = i == 0 ? textureCubeLod(s_fxCloudUpperA, local, 0.0).a : textureCubeLod(s_fxCloudBaseA, local, 0.0).a;
        float oldAlpha = alpha;
        if (share < 1.0)
            oldAlpha = i == 0 ? textureCubeLod(s_fxCloudOldUpperA, old, 0.0).a : textureCubeLod(s_fxCloudOldBaseA, old, 0.0).a;
        layers *= 1.0 - fxLayerOpacity(layer, share, alpha, oldAlpha);
    }
    return through * (1.0 - shown + shown * layers);
}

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
    vec3 world = vec3(dot(u_fxShaftWorld[0].xyz, direction), dot(u_fxShaftWorld[1].xyz, direction),
                      dot(u_fxShaftWorld[2].xyz, direction));
    if (sky <= 0.0 || world.y <= 0.0 || r2 >= 4.0)
    {
        gl_FragColor = vec4(0.0, sky, 0.0, 1.0);
        return;
    }
    float source = exp(-2.0 * r2) * (1.0 - smoothstep(1.0, 4.0, r2));
    gl_FragColor = vec4(sky * source * fxCloudTransmission(world), sky, 0.0, 1.0);
}
