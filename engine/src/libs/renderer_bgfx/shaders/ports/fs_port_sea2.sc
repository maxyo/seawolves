$input v_texcoord0, v_texcoord1, v_texcoord2, v_texcoord3, v_texcoord4, v_fog, v_foam, v_position, v_normal
// The sea's pixel program (technique Sea2 of src/techniques/weather/sea.fx, blended source + destination * alpha: the
// alpha is how much of the scene behind the water shows through). Lit from the wave field's slopes per pixel:
// - filtered slopes: each cascade's texture holds the mean slope per level (src/libs/sea, Synthesis::Slopes); the
//   normal follows the mean of what the pixel covers, its slope compressed (SEA_SLOPE_COMPRESSION) so steep facets
//   tilt less towards the sky and the sun;
// - the water look of the sea's settings (src/libs/sea README.md, "Water look"; seaLook below): the body in the depth's
//   colour and opacity, the reflected scene (seaReflected: the mirror, else the cube s_cube3) by the hour's Fresnel
//   curve, the sun's or moon's glare, in linear scene units like the lit materials, compressed into the picture as they are;
// - soft edges, the hulls' wakes (sea_wakes.sh); the sea's ship wake (sea_wakes.sh seaShipWake): its waves' slope
//   and its crest and contact foam;
// - whitecaps (src/libs/sea ocean_foam): the foam the worker accumulated where the main cascade's surface is squeezed
//   (v_foam.z), drawn above the settings' cutoff, through the foam pattern's red channel, faded with the distance
//   (v_foam.w), at the hour's opacity, in the hour's foam colour darkened by the foam's roughness (its material
//   brightness, 1 - roughness), over the water and what shows through it; with the foam on the long waves' breaking
//   crests (the coarsest cascade's) drawn alike, but not faded;
// - the surf's foam of a place's shore (seaSurfFoam);
// - a game's swash (sea_wakes.sh seaSwash): the foam the water carries up the shore's ground and back near the eye.
#define FF_SCENE_ENCODED 1 // the water look writes the picture's encoding itself
#include "port_ps.sh"
#include "fx_common.sh"
#include "fx_tonemap.sh"
#include "fx_cloud_shade.sh"
#include "sea_wakes.sh"
#include "sea_noise.sh"
SAMPLER2D(s_tex0, 0);     // the whitecaps' foam pattern (weather\\sea\\foam_pattern.dds, or the sea's own)
SAMPLER2D(s_tex1, 1);     // the game's foam texture (weather\\sea\\pena\\pena.tga): the wakes
SAMPLER2D(s_tex4, 4);     // cascade 0's slope moments (stage 4; the shim names units by their usual stage kind)
SAMPLER2D(s_cube0, 5);    // cascade 1's (stage 5)
SAMPLER2D(s_cube1, 6);    // cascade 2's (stage 6)
SAMPLERCUBE(s_cube3, 11); // the scene reflected (stage 3)
SAMPLER2D(s_seaDepth, 14);
SAMPLER2D(s_seaScene, 8); // the scene's colour behind the water (u_seaFx[6].x), as the picture holds it
SAMPLER2D(s_seaLace, 9);  // the foam lace pattern (weather\\sea\\foam_pattern2.dds, or the sea's own)
SAMPLERCUBE(s_seaReflection, 10); // s_cube3's depth along each face's axis (u_seaFx[6].z), packed as s_seaDepth
SAMPLER2D(s_vtex, 13);    // the wave field's samples (sea_surface.sh): the whitecaps' foam in the main cascade's .w
SAMPLER2D(s_seaMirror, 3); // the sea's mirror (u_seaFx[11].x): the scene from the camera mirrored in the still water
SAMPLER2D(s_seaMirrorDepth, 7); // its depth (u_seaFx[11].w), 0..1 by its rows
// [0] x: the exposure, y: soft edges, z: glint (each 0 or 1), w: far plane of the packed scene distance
// [1] xyz: towards the sun or moon (world)
// [2] yz: the sun's or moon's light (red, green; linear, times the exposure and the share of the sun the sky shows),
// w: 1 / edge depth (metres)
// [3] x: the weather's sky light against a clear day's (environment::State::fill_intensity), y: the sun's light on the
// level water (its strength times its height's sine, 0 by night), w: 1 when s_seaDepth
// holds the depth behind the water (the look's opacity follows it)
// [4] w: the light's blue
// [5] w: 1 when the light is the sun (else the moon)
// [6] x: 1 when s_seaScene holds the scene behind the water (the look then mixes it in linear light), z: 1 when
// s_seaReflection holds the reflection's depth, w: the far plane of its packing.
// [7..10] the mirror's rows: a direction d from the mirrored camera lands at clip (dot([7], (d, 1)), .. [10]), and the
// point s metres along it at the depth dot([9], (s d, 1)) / dot([10], (s d, 1));
// [11] x 1: s_seaMirror holds the mirror, yz the share of its half width and height it fades out over (its rows run
// top down on every backend: the shim draws a target turned over where the origin is at the bottom), w 1:
// s_seaMirrorDepth holds its depth.
uniform vec4 u_seaFx[12];
// u_psc (src/libs/sea/src/sea.cpp): [0] whitecaps: x the hour's opacity (0: none), y cutoff, z softness, w the
// pattern's repeats per metre; [1..3] cascade 0..2: xy the slope coordinate of the mesh's origin, z the slope
// coordinates per metre (1 / patch), w < 0: no such cascade; [4] rgb the hour's foam colour (linear), w its
// roughness; [5] x 1: the water's body lit by the weather's sky light (u_seaFx[3].x), y 1: the look's revision with a
// shallow zone (seaBodyGain, seaLookReflection), zw the world place of v_texcoord4.zw's origin; [7] zw the foam pattern's
// coordinate of the mesh's origin.
// The water look (the hour's appearance): [8] rgb the deep colour, w the water's brightness; [9] y 1: the main
// cascade sampled twice and warped (v_texcoord2: its two slope coordinates, v_texcoord3: the warp's derivatives;
// sea_surface.sh seaMainCascade), z the camera's height over the still water (the reflection cube is drawn from its
// mirror image below), w the reflection's intensity; [10] the reflection's clarity, distortion, sky brightness,
// Fresnel power; [11] its facing and grazing weights, brightness limit, w the far flat sea's strength; [12] the sun's
// glare intensity, sharpness, limit, w the far flat sea's end; [13] the moon's, w its start; [14] the opacity deep,
// shallow, its depth and curve; [15] x the colour's fade towards the deep (metres), y the reflected objects'
// brightness, z the absorption per metre, w the shore's fade; [16] rgb the shallow colour, w the sea floor's depth of
// the deep colour.
// The surf's foam (the settings' shore foam, seaSurfFoam): [17] the lace's intensity, cutoff, softness, the noise's
// scale; [18] its pattern size, lifetime, drift, distortion; [19] its band's near and far profile depth and their
// fades; [20] the phase offset, the front's offset and edge fade, the relief's normal strength; [21] the front's
// intensity, width, pattern size, speed; [22] the strength's variation: mask size, speed, minimum, maximum; [23] the
// surf's height, spacing, speed, w the clock (seconds, for the variation); [24] rgb the foam's colour (linear), w the
// clock's turn of the surf's phase (radians); [25] x the clock's whole turns (mod 4096), yz the surf map's centre
// (world x, z: the patterns' and noises' place is the world's, as the game hashes them), w 1 (0 where no surf is drawn:
// the ships' crest foam then reads the whitecaps' pattern).
// [26] x the share of a breaking crest the main cascade's foam shows on, over all of its samples (seaWhitecaps), yz the
// shallow colour's zone about the world's origin: its inner and outer radius (z 0: none; seaFloorColour), w 1: the
// water gives back what light does not come through it (seaClearWater).
// The shallows (seaShallows): [27] rgb the halvings of each channel per metre of water, w the depth they end at (0:
// none); [28] rgb the colour they give back, w the refraction's bend. [29] x how far the waves' slopes bend what is
// seen through the water (seaRefracted): the share of the picture's height at a slope of 1 (0: not),
// y 1: near objects are reflected more at a slant than the sky (seaNearObjects).

#define SEA_TWO_PI 6.28318530718
// The water's own roughness, into which the foam's blends (the material brightness of the whitecaps' colour).
#define SEA_WATER_ROUGHNESS 0.24
// The slope compression: the summed slope s lights as s / (1 + 1.33 |s|).
#define SEA_SLOPE_COMPRESSION 1.33
// The fixed-function finish (fog, alpha test); the technique has no vertex specular to add. Fog mode 5 (the scene's
// height fog, ff_finish.sh) reads the distance and height in v_fog and the cosine of the view's azimuth to the sun's;
// the sea's own fog (mode 4: the exponent of its factor in v_foam.x) takes the land's haze here: it begins at the
// haze's start, covers at most its maximum opacity (u_fxHaze, as fx_aerial.sh fxAerialFog) and mixes in the horizon's
// colour toward the view (fxHazeColour), so water and land at the same distance take the same share of it.
float seaToSun(vec3 toEye)
{
    return dot(-toEye.xz, u_fxHaze[3].xy) / max(length(toEye.xz), 1e-3);
}
// `land`: the share of the scene (not the sky) in what the still water there reflects: the haze's maximum opacity
// keeps far land's relief, and water that mirrors that land keeps it too; water that mirrors the sky takes the whole
// haze and meets the sky at the horizon. The morning mist over the water (`rise`: the water's height above the eye) is
// the land's: u_ffFs[2].x its density at the eye, y 1 / its layer's thickness.
vec4 seaFogged(vec4 color, float toSun, float exponent, float dist, float rise, float land)
{
    if (u_ffFs[1].w > 3.5 && u_ffFs[1].w < 4.5)
    {
        float reach = max(dist - u_fxHaze[1].w, 0.0) / max(dist, 1e-3);
        float r = rise * u_ffFs[2].y;
        float mist = u_ffFs[2].x * dist * (abs(r) > 1e-3 ? (1.0 - exp(-r)) / r : 1.0);
        float amount = (1.0 - u_fxHaze[0].w * land) * (1.0 - exp2(min(exponent, 0.0) * reach) * exp(-mist * reach));
        color.rgb = mix(color.rgb, ffFogColour(fxHazeColour(u_ffFs[1].rgb, toSun)), amount);
    }
    return color;
}
// The water's fog over its own light `color` (encoded): the sea's own (mode 4: the exponent of its factor) or the
// scene's height fog (mode 5). `fog`: v_fog with the cosine of the view's azimuth to the sun's in z.
vec3 seaFog(vec3 color, float land, vec4 fog, float exponent)
{
    if (u_ffFs[1].w > 4.5)
        return ffFogged(color, fog);
    return seaFogged(vec4(color, 1.0), fog.z, exponent, fog.x, fog.w, land).rgb;
}
// The picture of the water: its own light `water` (encoded) under the fog, and the reflected scene (`scene`: rgb its
// light, linear times the exposure, a its share of the water's colour) added after it. The reflection's passes drew
// the scene with its fog from the camera mirrored in the still water, along the whole path of its light (the scene,
// the water, the eye): it is hazed once, and the fog's own light over the water is that of the rest of its colour.
// Then the fixed-function finish without a fog (mode 5 at no distance, the factor 1 of mode 4; the other modes as
// the game set them). `raw`: v_fog.
vec4 seaFinishAt(vec4 water, float land, vec4 scene, vec4 fog, float exponent, vec4 raw, vec2 uv0, vec2 fragCoord)
{
    vec3 fogged = seaFog(water.rgb, land, fog, exponent) - scene.a * seaFog(vec3_splat(0.0), land, fog, exponent);
    vec3 color = fxEncode(fxSceneCompress(fxSceneExpand(fxDecode(max(fogged, vec3_splat(0.0)))) + scene.rgb));
    return ffFinishAt(vec4(color, water.a), vec4(u_ffFs[1].w > 4.5 ? 0.0 : 1.0, raw.yzw), uv0, vec3_splat(0.0),
                      fragCoord);
}
#define seaFinish(water, land, scene) seaFinishAt(water, land, scene, vec4(v_fog.xy, seaToSun(v_texcoord1.xyz), v_fog.w), v_foam.x, v_fog, v_texcoord0.xy, gl_FragCoord.xy)

// The main cascade's mean slope read at its two coordinates (sea_surface.sh seaMainCascade): the second's along the
// first's axes (rotated and scaled 0.83), both weighted and carried through the warp's derivatives.
vec2 seaMainSlope(vec2 first, vec2 second, vec4 warp)
{
    vec2 m2 = vec2(0.73284836 * second.x + 0.38966059 * second.y, -0.38966059 * second.x + 0.73284836 * second.y);
    vec2 m = 0.77395730 * first + 0.63323779 * m2;
    return vec2(m.x * (1.0 + warp.x) + m.y * warp.y, m.x * warp.z + m.y * (1.0 + warp.w));
}

// The whitecaps' foam the worker accumulated at the still point, per pixel as the game reads it: the main cascade's
// samples (rows size .. 2 size - 1 of the field) bilinearly at the still point's sample coordinate (u_psc[2], as its
// slopes). Where a pixel covers more than a sample the vertices' value (`atVertex`) takes over: it varies no faster
// than the pixels can show, as the game's mipmapped read does (`coarse`, seaFoamCoarse: 0 per pixel, 1 the vertices').
float seaFoamCoarse(vec2 still)
{
    vec2 footprint = fwidth(still * u_psc[2].z * float(textureSize(s_vtex, 0).x));
    return clamp(max(footprint.x, footprint.y) - 1.0, 0.0, 1.0);
}
// A cascade's foam (its rows `row` ..) bilinearly at the sample coordinate `t`.
float seaFoamSample(vec2 t, float size, float row)
{
    vec2 i = floor(t);
    vec2 f = t - i;
    vec2 w0 = mod(i, size);
    vec2 w1 = mod(i + 1.0, size);
    float a = texelFetch(s_vtex, ivec2(w0.x, w0.y + row), 0).w;
    float b = texelFetch(s_vtex, ivec2(w1.x, w0.y + row), 0).w;
    float c = texelFetch(s_vtex, ivec2(w0.x, w1.y + row), 0).w;
    float d = texelFetch(s_vtex, ivec2(w1.x, w1.y + row), 0).w;
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}
// The main cascade sampled twice (u_psc[9].y): the two reads mixed as the game mixes them (0.45).
float seaFoamAt(vec2 still, vec4 coordinates, float atVertex, float coarse)
{
    if (coarse >= 1.0)
        return atVertex;
    float size = float(textureSize(s_vtex, 0).x);
    float foam = u_psc[9].y > 0.5 ? mix(seaFoamSample(coordinates.xy * size, size, size),
                                        seaFoamSample(coordinates.zw * size, size, size), 0.45)
                                  : seaFoamSample((still * u_psc[2].z + u_psc[2].xy) * size, size, size);
    return mix(foam, atVertex, coarse);
}

// The whitecaps' cover at the still point (0: none) from the foam (`foamAt`: the vertices' accumulated foam, their
// distance fade, seaFoamCoarse), the long waves' crest foam (the coarsest cascade's, src/libs/sea ocean_foam
// CrestSource: not faded, those crests stand out far) and the roughness of the water there (its foam's blended in).
// `patternDx`, `patternDy`: the foam pattern coordinate's change across the pixel.
float seaWhitecaps(vec2 still, vec4 coordinates, vec3 foamAt, vec2 patternDx, vec2 patternDy, out float roughness)
{
    roughness = SEA_WATER_ROUGHNESS;
    if (u_psc[0].x <= 0.0)
        return 0.0;
    float made = seaFoamAt(still, coordinates, foamAt.x, foamAt.z);
    float base = smoothstep(u_psc[0].y, u_psc[0].y + u_psc[0].z, made) * foamAt.y;
    if (u_psc[1].w > 0.0)
    {
        // On a breaking crest the main cascade's foam shows from its first trace, not only above the cutoff; where
        // the pixel covers many of its samples, on the share it shows on over all of them.
        float size = float(textureSize(s_vtex, 0).x);
        float crest = clamp(seaFoamSample((still * u_psc[1].z + u_psc[1].xy) * size, size, 0.0), 0.0, 1.0);
        base = max(base, crest * mix(smoothstep(0.0, u_psc[0].y, made), u_psc[26].x, foamAt.z));
    }
    if (base <= 0.0)
        return 0.0;
    float pattern = clamp(texture2DGrad(s_tex0, still * u_psc[0].w + u_psc[7].zw, patternDx, patternDy).r, 0.0, 1.0);
    float cover = clamp(base * pattern * u_psc[0].x, 0.0, 1.0);
    roughness = mix(SEA_WATER_ROUGHNESS, u_psc[4].w, cover);
    return cover;
}

// The ray the reflection cube (`size` texels a side) is read along for `dir`: at least half a texel over the horizon.
// The cube holds nothing under it (its faces are clipped at the still water), and a filtered read right at the horizon
// blended half of that in.
vec3 seaCubeRay(vec3 dir, float size)
{
    return vec3(dir.x, max(dir.y, max(abs(dir.x), abs(dir.z)) / size), dir.z);
}

// A texel of the mirror (radians up, about the view's middle).
float seaMirrorStep()
{
    return 2.0 / (float(textureSize(s_seaMirror, 0).y) * max(length(u_seaFx[8].xyz), 0.01));
}

// The scene reflected towards `dir` from the mirrored camera, as the picture holds it: the mirror where `dir` lands in
// its frame (it is drawn every frame at a fraction of the scene's size), faded out over its margin into the reflection
// cube (drawn from the same point by turns, a face 128 texels).
// Where `dir` from the mirrored camera lands in the mirror: xy its texture coordinate, z the mirror's share there (1
// inside its frame, easing out over its margin, 0 beyond it or without a mirror).
//
// The mirror holds only what stands above the water: under a shore's or a hull's waterline its texels are empty and
// show the sky. Filtered across the waterline they parted everything that stands in the water from its reflection by a
// light strip, a few pixels high and plain to see under far islands. So it is read a texel higher: none of the four
// texels of a filtered read then lies under the waterline that `dir` meets.
vec3 seaMirrorAt(vec3 dir)
{
    if (u_seaFx[11].x < 0.5)
        return vec3_splat(0.0);
    vec4 d = vec4(dir.x, dir.y + seaMirrorStep(), dir.z, 1.0);
    vec3 clip = vec3(dot(u_seaFx[7], d), dot(u_seaFx[8], d), dot(u_seaFx[10], d));
    if (clip.z <= 0.0)
        return vec3_splat(0.0);
    vec2 ndc = clip.xy / clip.z;
    vec2 inside = (1.0 - abs(ndc)) / max(u_seaFx[11].yz, vec2_splat(0.001));
    float weight = clamp(min(inside.x, inside.y), 0.0, 1.0);
    return vec3(0.5 + 0.5 * ndc.x, 0.5 - 0.5 * ndc.y, weight * weight * (3.0 - 2.0 * weight));
}

vec3 seaReflected(vec3 dir)
{
    vec3 at = seaMirrorAt(dir);
    vec3 cubeRay = seaCubeRay(dir, float(textureSize(s_cube3, 0).x));
    if (at.z <= 0.0)
        return textureCubeLod(s_cube3, cubeRay, 0.0).rgb;
    // The mirrors are cleared to 0: a texel left so (the sky the whole scene's mirror leaves out) takes the cube. The
    // alpha the game's draws write is theirs (a texture's, a material's), not a coverage: it is not a weight. Each of
    // the four texels a filtered read blends is resolved first (drawn: its colour, else the cube's) and the four are
    // blended: filtered together, a drawn texel next to a cleared one came out darkened towards black, and along the
    // edge of the reflected land the waves' rays picked those dark texels as scattered black dots.
    vec2 size = vec2(textureSize(s_seaMirror, 0));
    vec2 t = at.xy * size - 0.5;
    vec2 i = floor(t);
    vec2 f = t - i;
    ivec2 top = ivec2(size) - 1;
    ivec2 p0 = clamp(ivec2(i), ivec2(0, 0), top);
    ivec2 p1 = clamp(ivec2(i) + 1, ivec2(0, 0), top);
    vec4 a = texelFetch(s_seaMirror, p0, 0);
    vec4 b = texelFetch(s_seaMirror, ivec2(p1.x, p0.y), 0);
    vec4 c = texelFetch(s_seaMirror, ivec2(p0.x, p1.y), 0);
    vec4 d = texelFetch(s_seaMirror, p1, 0);
    vec4 drawn = step(0.5 / 255.0, vec4(max(max(a.r, a.g), max(a.b, a.a)), max(max(b.r, b.g), max(b.b, b.a)),
                                        max(max(c.r, c.g), max(c.b, c.a)), max(max(d.r, d.g), max(d.b, d.a))));
    // The cube is read only where something of it shows: a cleared texel, the mirror's margin.
    vec3 cube = vec3_splat(0.0);
    if (at.z < 1.0 || dot(drawn, vec4_splat(1.0)) < 4.0)
        cube = textureCubeLod(s_cube3, cubeRay, 0.0).rgb;
    vec3 ra = mix(cube, a.rgb, drawn.x);
    vec3 rb = mix(cube, b.rgb, drawn.y);
    vec3 rc = mix(cube, c.rgb, drawn.z);
    vec3 rd = mix(cube, d.rgb, drawn.w);
    vec3 mirrored = mix(mix(ra, rb, f.x), mix(rc, rd, f.x), f.y);
    return mix(cube, mirrored, at.z);
}

// The reflected scene (seaReflected) in linear scene units times the exposure; blurred over a cone of `radius`
// radians by four more taps (neither the cube nor the mirror has mips).
vec3 seaLookSky(vec3 dir, float radius)
{
    vec3 c = seaReflected(dir);
    if (radius > 0.0)
    {
        vec3 t = normalize(cross(dir, abs(dir.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
        vec3 b = cross(dir, t);
        for (int i = 0; i < 2; i++)
        {
            vec3 side = radius * (i == 0 ? t : b);
            c += seaReflected(normalize(dir + side)) + seaReflected(normalize(dir - side));
        }
        c *= 0.2;
    }
    return fxSceneExpand(fxDecode(c));
}

// What the reflection cube holds towards `dir` (s_seaReflection: its depth along the face's axis): xyz the surface
// there from the capture point (metres), w that depth; w < 0 where it holds the sky.
vec4 seaCubeSurface(vec3 dir)
{
    float packed = dot(textureCube(s_seaReflection, dir).rgb, vec3(1.0, 1.0 / 255.0, 1.0 / 65025.0));
    if (packed >= 0.9999)
        return vec4(0.0, 0.0, 0.0, -1.0);
    vec3 a = abs(dir);
    float axis = packed * u_seaFx[6].w;
    return vec4(dir * (axis / max(a.x, max(a.y, a.z))), axis);
}

// A surface the reflection holds (`surface` from the mirrored camera, `texel` metres a texel of its depth there) judged
// for the still water `reach` metres from the mirrored camera along `toward`: z kept, 1 when it stands behind the water
// along `toward`, ramping in over one to two texels (a surface in front of the water cannot be its reflection); x the
// part of that which is near: 1 within 120 m of the mirrored camera, 0 from 240 m; y how far the waves bend the ray
// there: how far behind the water it stands over its own distance (0 for a surface touching the water: the waves do not
// distort it; 1 far away); w 0 (the sky: (0, 1, 0, 1)).
vec4 seaSurfaceJudged(vec3 surface, float texel, float reach, vec3 toward)
{
    float behind = dot(surface, toward) - reach;
    float keep = clamp(behind / texel + 2.0, 0.0, 1.0);
    keep = keep * keep * (3.0 - 2.0 * keep);
    float away = length(surface);
    return vec4(keep * (1.0 - smoothstep(120.0, 240.0, away)),
                clamp((behind - 2.0 * texel) / max(away, 0.001), 0.0, 1.0), keep, 0.0);
}

// One texel of the cube's depth judged (seaSurfaceJudged).
vec4 seaCubeTexel(vec3 dir, float reach, vec3 toward)
{
    vec4 surface = seaCubeSurface(dir);
    if (surface.w < 0.0)
        return vec4(0.0, 1.0, 0.0, 1.0);
    return seaSurfaceJudged(surface.xyz, max(2.0 * surface.w / float(textureSize(s_seaReflection, 0).x), 0.01), reach,
                            toward);
}

// The cube's depth towards `dir` judged at the four texel centres around it (seaCubeTexel) and weighted bilinearly, as
// a filtered read weighs them: the depth's texels hold no values that may be blended (sky or object, in front of the
// water or behind it), so each is judged first and the judgements are blended. Taken from the nearest texel alone,
// each judgement changed in whole texels of the cube (about 0.7 degrees, tens of pixels on a phone): the
// reflections of hulls, masts and land stood in blocks that jumped as the camera turned.
vec4 seaCubeJudged(vec3 dir, float reach, vec3 toward)
{
    float size = float(textureSize(s_seaReflection, 0).x);
    dir = seaCubeRay(dir, size);
    vec3 a = abs(dir);
    vec3 major;
    vec3 u;
    vec3 v;
    if (a.x >= a.y && a.x >= a.z)
    {
        major = vec3(sign(dir.x), 0.0, 0.0);
        u = vec3(0.0, 1.0, 0.0);
        v = vec3(0.0, 0.0, 1.0);
    }
    else if (a.y >= a.z)
    {
        major = vec3(0.0, sign(dir.y), 0.0);
        u = vec3(1.0, 0.0, 0.0);
        v = vec3(0.0, 0.0, 1.0);
    }
    else
    {
        major = vec3(0.0, 0.0, sign(dir.z));
        u = vec3(1.0, 0.0, 0.0);
        v = vec3(0.0, 1.0, 0.0);
    }
    // The texel grid of the face along its two other axes (any turn or flip of a face maps texel centres to texel
    // centres); the centres just past an edge lie on the neighbouring face.
    vec2 t = (vec2(dot(dir, u), dot(dir, v)) / max(a.x, max(a.y, a.z)) * 0.5 + 0.5) * size - 0.5;
    vec2 i = floor(t);
    vec2 f = t - i;
    vec2 c0 = (i + 0.5) * (2.0 / size) - 1.0;
    vec2 c1 = c0 + 2.0 / size;
    vec4 low = mix(seaCubeTexel(major + u * c0.x + v * c0.y, reach, toward),
                   seaCubeTexel(major + u * c1.x + v * c0.y, reach, toward), f.x);
    vec4 high = mix(seaCubeTexel(major + u * c0.x + v * c1.y, reach, toward),
                    seaCubeTexel(major + u * c1.x + v * c1.y, reach, toward), f.x);
    return mix(low, high, f.y);
}

// One texel of the mirror's depth at `uv` (seaSurfaceJudged): what it holds `dir` from the mirrored camera, at the
// distance its depth gives along `dir` by the mirror's rows; cleared (1): the sky.
vec4 seaMirrorTexel(vec2 uv, vec3 dir, float reach, vec3 toward)
{
    float z = texture2DLod(s_seaMirrorDepth, uv, 0.0).r;
    if (z >= 1.0)
        return vec4(0.0, 1.0, 0.0, 1.0);
    // Both terms change sign together with the projection's depth convention (with the 0..1 depth the rows' w term is
    // negative, and so is the denominator): the distance is their ratio's size.
    vec4 d = vec4(dir, 0.0);
    float distance = abs(u_seaFx[9].w - z * u_seaFx[10].w) /
                     max(abs(z * dot(u_seaFx[10], d) - dot(u_seaFx[9], d)), 1.0e-6);
    // Nor can the water's own distance be told closer than a pixel of the picture: near the horizon one covers
    // kilometres of it, and its middle may lie behind the shore it reaches up to.
    float pixel = 2.0 * u_viewTexel.y / max(length(u_seaFx[8].xyz), 0.01) * reach * reach / max(u_psc[9].z, 0.1);
    float texel = max(max(2.0 * distance / float(textureSize(s_seaMirrorDepth, 0).y), pixel), 0.01);
    return seaSurfaceJudged(dir * distance, texel, reach, toward);
}

// The mirror's depth at `uv` (towards `dir`) judged at the four texel centres around it and weighted bilinearly, as the
// cube's (seaCubeJudged).
vec4 seaMirrorJudged(vec2 uv, vec3 dir, float reach, vec3 toward)
{
    vec2 size = vec2(textureSize(s_seaMirrorDepth, 0));
    vec2 t = uv * size - 0.5;
    vec2 i = floor(t);
    vec2 f = t - i;
    vec2 c0 = (i + 0.5) / size;
    vec2 c1 = (i + 1.5) / size;
    vec4 low = mix(seaMirrorTexel(c0, dir, reach, toward), seaMirrorTexel(vec2(c1.x, c0.y), dir, reach, toward), f.x);
    vec4 high = mix(seaMirrorTexel(vec2(c0.x, c1.y), dir, reach, toward), seaMirrorTexel(c1, dir, reach, toward), f.x);
    return mix(low, high, f.y);
}

// What the reflection holds towards `dir` judged for the still water `reach` metres from the mirrored camera along
// `toward` (seaSurfaceJudged): by the mirror's own depth where the mirror supplies the colour (seaMirrorAt), by the
// cube's where the cube does: each decision is taken where its colour is read.
vec4 seaJudged(vec3 dir, float reach, vec3 toward)
{
    vec3 at = u_seaFx[11].w > 0.5 ? seaMirrorAt(dir) : vec3_splat(0.0);
    vec4 judged = vec4_splat(0.0);
    if (at.z < 1.0)
        judged = seaCubeJudged(dir, reach, toward);
    if (at.z > 0.0)
        judged = mix(judged, seaMirrorJudged(at.xy, dir, reach, toward), at.z);
    return judged;
}

// A texel of what the reflection is read from, the mirror or the cube (radians up, about the view's middle).
float seaReflectionTexel()
{
    return u_seaFx[11].x > 0.5
               ? seaMirrorStep()
               : 2.0 / float(textureSize(s_cube3, 0).x);
}

// The reflection with its depth (seaJudged): the waves bend the ray of the still reflection (`stillRay` -> `dir`) only
// by how far behind the water what it shows stands, a bent ray that meets a surface in front of the water keeps the
// still one's, the sky comes from whichever ray met it; sky and objects each at the hour's strength. `reach`: how far
// from the mirrored camera along `stillRay` the still water lies that the camera's ray meets. `spread`: how much the
// bent ray changes from this pixel to the next (radians, before the share the depth allows): the bent ray is read at
// two points over that range (towards the zenith, where a grazing view's rays change most), as the eye averages
// neighbouring pixels: as far apart as spreads the light like the three points -range, 0, range weighted 1 2 1. Within
// half a texel of the reflection (seaReflectionTexel), where both would read the same texels, one read does. Read along
// one ray, each pixel chose between the reflected land and the sky by its own slope, and over the far water, where the
// whole image of a coast spans less than the waves' bend, that choice was a scatter of single pixels that changed every
// frame.
// `straight`: what the still ray itself meets (seaJudged of it). `close`: the near objects' part of the objects shown,
// told for each read by what it met: told once by the still ray, a mast or a rope it met, a pixel wide, gave the near
// objects' weight to the land the bent ray showed there, in bright dots that came and went with the waves.
vec3 seaLookDepthReflection(vec3 dir, vec3 stillRay, vec4 straight, float reach, float blur, float spread,
                            out vec4 scene, out float close)
{
    vec3 toward = stillRay;
    vec3 bend = dir - stillRay;
    vec3 ray = normalize(toward + (bend - toward * dot(bend, toward)) * straight.y);
    vec3 up = normalize(vec3(0.0, 1.0, 0.0) - ray * ray.y + vec3(0.0, 1.0e-4, 0.0));
    float range = spread * straight.y;
    // The still ray's colour shows only where a bent ray met something else than it: read at the first tap that needs it.
    vec3 still = vec3_splat(0.0);
    bool stillRead = false;
    vec3 light = vec3_splat(0.0);
    scene = vec4_splat(0.0);
    close = 0.0;
    bool apart = range > 0.5 * seaReflectionTexel();
    float share = apart ? 0.5 : 1.0;
    for (int i = 0; i < 2; i++)
    {
        if (i == 1 && !apart)
            break;
        float offset = apart ? (i == 0 ? -0.7071 : 0.7071) * range : 0.0;
        vec3 tap = normalize(ray + up * offset);
        tap.y = max(tap.y, 0.0);
        vec4 bent = seaJudged(tap, reach, toward);
        float bentObject = bent.z;
        float straightObject = straight.z * (1.0 - bent.z - bent.w);
        vec3 seen = seaLookSky(tap, blur);
        float stillSky = (1.0 - bent.w) * straight.w;
        if (!stillRead && (stillSky > 0.0 || straightObject > 0.0))
        {
            still = seaLookSky(toward, 0.0);
            stillRead = true;
        }
        vec3 sky = mix(seen, still, stillSky);
        float objects = clamp(bentObject + straightObject, 0.0, 1.0);
        vec3 shown = (seen * bentObject + still * straightObject) * max(u_psc[15].y, 0.0);
        light += share * (sky * (1.0 - objects) * max(u_psc[10].z, 0.0) + shown);
        scene += share * vec4(shown, objects);
        close += share * (bent.x + straight.x * (1.0 - bent.z - bent.w));
    }
    close = clamp(close / max(scene.a, 1.0e-4), 0.0, 1.0);
    return light;
}

// The reflection along `dir` (`stillRay` the ray a still surface reflects, `reach` as seaLookDepthReflection's), never
// below the horizon. Its peak is eased under the hour's limit:
// above a knee at half the limit it follows knee (2 - knee / peak), which meets the limit as the peak grows; the
// look's revision with a shallow zone (u_psc[5].y) keeps it whole to three quarters of the limit and eases the rest
// over the quarter left, x h / (x + h) for the excess x and that headroom h. `scene`:
// the objects' part of it (seaLookDepthReflection; none without the reflection's depth, which alone tells them from the
// sky).
vec3 seaLookReflection(vec3 dir, vec3 stillRay, vec4 straight, float reach, float spread, out vec4 scene,
                       out float close)
{
    float blur = 0.06 * (1.0 - clamp(u_psc[10].x, 0.0, 1.0));
    vec3 light;
    scene = vec4_splat(0.0);
    close = 0.0;
    if (u_seaFx[6].z > 0.5 || u_seaFx[11].w > 0.5)
        light = seaLookDepthReflection(dir, stillRay, straight, reach, blur, spread, scene, close);
    else
        light = seaLookSky(vec3(dir.x, max(dir.y, 0.0), dir.z), blur) * max(u_psc[10].z, 0.0);
    float limit = max(u_psc[11].z, 0.0) * u_seaFx[0].x;
    float knee = (u_psc[5].y > 0.5 ? 0.75 : 0.5) * limit;
    float peak = max(light.r, max(light.g, light.b));
    if (peak > knee)
    {
        float t = knee / peak;
        float excess = peak - knee;
        float headroom = limit - knee;
        float eased = u_psc[5].y > 0.5 ? (knee + excess * headroom / max(excess + headroom, 1.0e-5)) / peak : t * (2.0 - t);
        light *= eased;
        scene.rgb *= eased;
    }
    return light;
}

// The reflection's weight: from the facing weight to the grazing one along the hour's Fresnel curve.
float seaLookReflectionWeight(float cosine, float facing, float grazing)
{
    float fresnel = pow(1.0 - clamp(cosine, 0.0, 1.0), max(u_psc[10].w, 0.001));
    return mix(min(facing, grazing), grazing, fresnel);
}

// The weight of the near objects in it: the same curve over the look's slant (its sine squared to half the power), which
// shows them well before a grazing look.
float seaNearObjects(float cosine, float facing, float grazing)
{
    float slant = pow(max(1.0 - cosine * cosine, 0.0), 0.5 * max(u_psc[10].w, 0.001));
    return mix(min(facing, grazing), grazing, slant);
}

// The sun's or moon's glare: a Phong lobe of the hour's sharpness, normalised to keep its energy ((n + 2) / 2 pi), its
// sharpness lowered by the slopes the pixel hides (Toksvig, "Mipmapping Normal Maps", 2005), reddened towards the
// horizon for the sun, its peak capped at the hour's limit.
vec3 seaLookGlare(vec3 n, vec3 e, float variance)
{
    vec3 l = u_seaFx[1].xyz;
    vec3 light = vec3(u_seaFx[2].yz, u_seaFx[4].w);
    float brightest = max(light.r, max(light.g, light.b));
    if (brightest <= 0.0)
        return vec3_splat(0.0);
    vec3 settings = u_seaFx[5].w > 0.5 ? u_psc[12].xyz : u_psc[13].xyz; // intensity, sharpness, limit
    float sharp = max(settings.y, 1.0);
    float widened = sharp / (1.0 + sharp * variance);
    float energy = (widened + 2.0) / (sharp + 2.0);
    float lobe = energy * pow(max(dot(reflect(-l, n), e), 0.0), widened);
    float low = u_seaFx[5].w > 0.5 ? 0.65 * (1.0 - smoothstep(0.02, 0.22, l.y)) : 0.0;
    vec3 colour = mix(light / brightest, vec3(1.0, 0.52, 0.22), low) * (brightest * max(settings.x, 0.0));
    vec3 glare = colour * lobe;
    float cap = max(settings.z, 0.0) * u_seaFx[0].x;
    if (cap <= 0.0)
        return vec3_splat(0.0);
    float over = max(max(glare.r, glare.g), max(glare.b, 0.00001)) / cap;
    return glare * smoothstep(-0.02, 0.05, l.y) / max(over, 1.0);
}

// The share of the deep colour over the sea floor (`floorDepth`, v_texcoord4.xy: the water's depth there and the floor
// map's coverage, sea_surface.sh seaFloorDepth): a smooth curve from the shallow colour to the deep one over the
// last `fade` metres down to the deep colour's depth; 1 (deep) where no floor is mapped. A location's shallow zone
// (u_psc[26].yz) is shallow about the world's origin whatever lies under it: the shallower of the two holds. `at` the
// place in the world.
float seaFloorColour(vec2 floorDepth, vec2 at)
{
    float deep = u_psc[16].w;
    float fade = u_psc[15].x;
    float zone = 1.0;
    if (u_psc[26].z > 0.0)
        zone = u_psc[26].y < u_psc[26].z ? smoothstep(u_psc[26].y, u_psc[26].z, length(at)) : step(u_psc[26].z, length(at));
    if (floorDepth.y <= 0.0 || deep <= 0.0 || fade <= 0.0)
        return zone;
    float end = max(deep, 0.001);
    float t = clamp((floorDepth.x - end) / min(max(fade, 0.001), end) + 1.0, 0.0, 1.0);
    return min(zone, mix(1.0, t * t * (3.0 - 2.0 * t), floorDepth.y));
}

// How bright the water's body shows: the hour's brightness times the material's (`material`, 1 - roughness); in the
// look's revision with a shallow zone times calm water's share and the sun's light on it instead.
float seaBodyGain(float material)
{
    return max(u_psc[8].w, 0.0) * (u_psc[5].y > 0.5 ? 0.76 + 0.44 * clamp(u_seaFx[3].y, 0.0, 1.5) : material);
}

// The surf's foam: what one breaking wave leaves on the water (seaSurfFoam below and its parts).
// The share of the foam at the band's profile `depth`: between u_psc[19]'s near and far depths, each edge faded over
// its own width (both widths squeezed together when the zone is narrower than they are).
float seaSurfZone(float depth)
{
    vec4 zone = u_psc[19];
    float nearEdge = max(zone.x, 0.0);
    float farEdge = max(zone.y, nearEdge + 0.01);
    float nearFade = nearEdge > 0.0 ? max(zone.z, 0.001) : 0.0;
    float farFade = max(zone.w, 0.001);
    float squeeze = min(1.0, (farEdge - nearEdge) / (nearFade + farFade));
    float fromNear = nearFade > 0.0 ? smoothstep(nearEdge, nearEdge + squeeze * nearFade, depth) : 1.0;
    return fromNear * (1.0 - smoothstep(farEdge - squeeze * farFade, farEdge, depth));
}

// Opacity from a foam pattern's value at the given intensity: saturates as the pattern thickens.
float seaSurfDensity(float intensity, float pattern)
{
    return 1.0 - exp2(-4.3 * intensity * pattern);
}

// The lace pattern at `uv` (footprint `dx`, `dy` per pixel): s_seaLace's red. The footprint is the place's own: the pattern's place jumps with each wave, whose implicit derivatives would
// pick a mip that averages the lace's thin strands into grey.
float seaSurfLacePattern(vec2 uv, vec2 dx, vec2 dy)
{
    return texture2DGrad(s_seaLace, uv, dx, dy).r;
}

// A finer copy of the lace turned by 41 degrees and 2.3 times smaller, which breaks the pattern's repeats.
vec2 seaSurfFiner(vec2 v)
{
    return vec2(1.7358 * v.x - 1.5089 * v.y, 1.5089 * v.x + 1.7358 * v.y);
}

// The lace a wave leaves behind it: born within a moment of the crest's passing, carried shoreward at the drift
// speed, eaten away as it ages and gone at the end of its lifetime. `age` seconds since its birth, `shift` the
// wave's own placement of the pattern, `place` the pattern's place before the drift; `relief` its height.
float seaSurfLace(vec2 place, vec2 shoreward, float age, vec2 shift, vec2 dx, vec2 dy, out float relief)
{
    vec4 lace = u_psc[17]; // intensity, cutoff, softness, noise scale
    vec4 trail = u_psc[18]; // pattern size, lifetime, drift, distortion
    relief = 0.0;
    float lifetime = max(trail.y, 0.001);
    if (lace.x <= 0.0 || age >= lifetime)
        return 0.0;
    float size = max(trail.x, 0.001);
    float life = age / lifetime;
    vec2 uv = (place - shoreward * trail.z * age) / size + shift;
    float coarse = seaSurfLacePattern(uv, dx / size, dy / size);
    float fine = seaSurfLacePattern(seaSurfFiner(uv), seaSurfFiner(dx / size), seaSurfFiner(dy / size));
    float pattern = coarse * (0.8 + 0.2 * fine);
    float threshold = 0.4 * lace.y + 0.25 * smoothstep(0.1, 1.0, life);
    float eaten = smoothstep(threshold, threshold + max(0.04 * lace.z, 0.0001), pattern);
    float shown = smoothstep(0.0, min(0.15, lifetime / 7.0), age) * (1.0 - smoothstep(0.6, 1.0, life));
    float cover = min(lace.x, 1.0) * shown * eaten * seaSurfDensity(lace.x, pattern);
    relief = coarse * cover;
    return cover;
}

// The foam riding a crest: a window of the wave around its crest (`turn`: where in the wave the point is, 0 the
// window's centre, in turns of -0.5 .. 0.5), its pattern drifting shoreward while the window passes.
float seaSurfFront(vec2 place, vec2 shoreward, float turn, float period, vec2 shift, vec2 dx, vec2 dy, inout float relief)
{
    vec4 front = u_psc[21]; // intensity, width, pattern size, speed
    if (front.x <= 0.0)
        return 0.0;
    float reach = 0.5 * max(front.y, 0.001); // the window's half width
    float edge = max(u_psc[20].z, 0.0001);
    float window = 1.0 - smoothstep(reach * max(1.0 - edge, 0.0), reach * max(edge, 1.0), abs(turn));
    if (window <= 0.001)
        return 0.0;
    float size = max(front.z, 0.001);
    float since = (turn + reach) * period;
    vec2 uv = (place - shoreward * front.w * since) / size + shift;
    float pattern = texture2DGrad(s_tex0, uv, dx / size, dy / size).r;
    float cover = window * smoothstep(0.03, 0.35, pattern) * seaSurfDensity(front.x, pattern);
    relief = mix(relief, pattern, cover);
    return cover;
}

// The foam of a place's surf at `at` metres from the surf map's centre (`atDx`, `atDy` its change across the pixel):
// a lace behind each breaking wave and a front on its crest, inside the band's depth zone, both displaced by a slow
// noise, their strength varying slowly over the place, broken into broad patches. `band` and `wave` are the vertex's
// (sea_surface.sh seaBreakerInputs). Returns the opacity; `relief` the foam's height for its light.
float seaSurfFoam(vec2 at, vec2 atDx, vec2 atDy, vec4 band, vec2 wave, out float relief)
{
    relief = 0.0;
    vec4 surf = u_psc[23]; // height, spacing, speed, clock
    if (band.y <= 0.0001 || surf.x <= 0.0 || (u_psc[17].x <= 0.0 && u_psc[21].x <= 0.0))
        return 0.0;
    float zone = seaSurfZone(band.x);
    if (zone <= 0.001)
        return 0.0;

    // The world's place: the patterns and noises stay put while the mesh's origin moves.
    vec2 world = at + u_psc[25].yz;
    vec2 jitter = seaValueNoise2(world * max(u_psc[17].w, 0.001) / (8.0 * max(u_psc[18].x, 0.001))) - 0.5;
    vec2 place = world + jitter * u_psc[18].w;
    // Where in its wave the point is, in turns: the lace is born 0.04 of a wave ahead of the crest's peak (seaCrestShape
    // peaks at 0.2165 of the wave), moved by the settings' phase offset and a little by the noise.
    float turns = (wave.x + u_psc[24].w) / SEA_TWO_PI - 0.177 + u_psc[20].x + 0.04 * jitter.x;
    float period = max(u_psc[23].y, 0.001) / max(u_psc[23].z, 0.0001);
    float index = floor(turns) + u_psc[25].x;
    float laceRelief;
    float lace = seaSurfLace(place, band.zw, fract(turns) * period, seaCellHash(vec2(index, 1.0)), atDx, atDy,
                             laceRelief);
    relief = laceRelief;
    float frontTurns = turns + u_psc[20].y + 0.5;
    float front = seaSurfFront(place, band.zw, fract(frontTurns) - 0.5, period,
                               seaCellHash(vec2(floor(frontTurns) + u_psc[25].x, 2.0)), atDx, atDy, relief);
    float cover = 1.0 - (1.0 - lace) * (1.0 - front);
    if (cover <= 0.0001)
        return 0.0;

    // The strength drifts slowly over the place between the settings' least and greatest.
    vec4 variation = u_psc[22]; // mask size, speed, least, greatest
    float strength = max(variation.z, 0.0);
    if (abs(variation.w - variation.z) >= 0.0001)
    {
        vec2 drifted = world - vec2(0.7071, 0.7071) * variation.y * u_psc[23].w;
        float mask = seaValueNoise(drifted / max(variation.x, 0.001));
        strength = max(mix(variation.z, variation.w, smoothstep(0.25, 0.75, mask)), 0.0);
    }
    float weight = max(wave.y * zone * clamp(band.y, 0.0, 1.0) * strength, 0.0);
    // Broad gaps, which the fine pattern alone loses in its mips.
    float patches = u_psc[17].w > 0.0 ? smoothstep(0.15, 0.7, jitter.y + 0.5) : 1.0;
    relief *= 0.06 * min(weight, 1.0) * patches;
    // The cover laid `weight` times over itself.
    return (1.0 - exp2(weight * log2(1.0 - min(cover, 0.9999)))) * patches;
}

// The surf foam's light: its relief (the height's screen derivatives on the surface) lit against the flat water's,
// both 0.4 + 0.6 of the light's cosine.
// The normal `n` bent by a relief whose height changes by `gradient` across the pixel (its screen derivatives) times
// `strength`, over the surface whose position changes by `dx`, `dy` across it (the surface gradient's bump mapping).
vec3 seaReliefNormal(vec3 n, vec3 dx, vec3 dy, vec2 gradient, float strength)
{
    vec3 tx = cross(dy, n), ty = cross(n, dx);
    float det = dot(dx, tx);
    vec3 relief = n;
    if (abs(det) >= 1.0e-8 && strength != 0.0)
    {
        vec3 p = abs(det) * n - sign(det) * strength * (tx * gradient.x + ty * gradient.y);
        float m = max(abs(p.x), max(abs(p.y), abs(p.z)));
        if (m > 1.0e-12)
            relief = normalize(p / m);
    }
    return relief;
}

float seaShoreFoamLight(vec3 n, vec3 position, float height)
{
    vec3 relief = seaReliefNormal(n, dFdx(position), dFdy(position), vec2(dFdx(height), dFdy(height)), u_psc[20].w);
    vec3 l = u_seaFx[1].xyz;
    return (0.4 + 0.6 * max(dot(relief, l), 0.0)) / (0.4 + 0.6 * max(dot(n, l), 0.0));
}

// The normal the sky is reflected on: the waves' under the hour's distortion.
vec3 seaReflectingNormal(vec3 n)
{
    float distortion = max(u_psc[10].y, 0.0);
    return normalize(vec3(n.x * distortion, max(n.y, 0.001), n.z * distortion));
}

// How much of the far flat sea's look the water `range` metres away takes.
float seaFlatShare(float range)
{
    return clamp(u_psc[11].w, 0.0, 1.0) * smoothstep(u_psc[13].w, max(u_psc[12].w, u_psc[13].w + 1.0), range);
}

// The reflections of the near waves (`near`, on the normal n) and of the far flat sea (`flatSea`), each with its reflected objects
// (seaLookReflection). One loop, so the program holds the reflection's reads once; the still ray, which both share
// seen from above, is judged once for them and for the haze: `land`, what of the scene the still water reflects here
// (seaFog; 1 without the reflection's depth). `variance`: the normal's change across the pixel. `close`: the near
// objects' part of the near waves' (seaLookDepthReflection).
void seaReflections(vec3 n, vec3 e, float reach, float variance, float range, out vec3 near, out vec4 nearScene,
                    out vec3 flatSea, out vec4 flatScene, out float land,
                    out float close)
{
    near = vec3_splat(0.0);
    nearScene = vec4_splat(0.0);
    flatSea = vec3_splat(0.0);
    flatScene = vec4_splat(0.0);
    land = 1.0;
    close = 0.0;
    vec3 flatRay = vec3(-e.x, abs(e.y), -e.z);
    bool judges = u_seaFx[6].z > 0.5 || u_seaFx[11].w > 0.5;
    vec4 straight = vec4_splat(0.0);
    for (int k = 0; k < 2; k++)
    {
        // Of the two looks only the ones the water here takes: the near waves' up to where the flat sea's is all of it.
        float horizon = seaFlatShare(range);
        bool shows = u_psc[9].w > 0.0 && (k == 0 ? horizon < 1.0 : horizon > 0.0);
        vec3 stillRay = k == 0 ? vec3(-e.x, e.y, -e.z) : flatRay;
        if (judges && (k == 0 || (shows && e.y < 0.0)))
            straight = seaJudged(stillRay, reach, stillRay);
        if (judges && k == 0)
            land = straight.z;
        if (!shows)
            continue;
        // The bent ray turns by twice the reflecting normal's tilt: its change across the pixel is the normal's
        // scaled by the hour's distortion.
        float spread = k == 0 ? 2.0 * max(u_psc[10].y, 0.0) * sqrt(max(variance, 0.0)) : 0.0;
        vec4 objects;
        float nearby;
        vec3 light = seaLookReflection(k == 0 ? reflect(-e, seaReflectingNormal(n)) : flatRay, stillRay, straight, reach,
                                       spread, objects, nearby);
        if (k == 0)
        {
            near = light;
            nearScene = objects;
            close = nearby;
        }
        else
        {
            flatSea = light;
            flatScene = objects;
        }
    }
}

// Where the water at `uv` shows what lies under it (`gap` metres of view depth behind it): moved by the wave's slope
// across the look, less in thin water, at a glancing look and far away. Kept only where it lands under the water, the
// gap then that place's. `toEye` from the water to the eye, `slant` metres of the look per metre of view depth, `dx`
// and `dy` the look's change per pixel to the right and along gl_FragCoord.y.
vec2 seaRefracted(vec2 uv, vec3 n, vec3 toEye, vec3 dx, vec3 dy, float slant, inout float gap)
{
    float range = length(toEye);
    vec3 e = toEye / range;
    if (u_psc[29].x <= 0.0 || gap <= 0.0 || e.y <= 0.0)
        return uv;
    float grazing = clamp(0.84 * pow(1.0 - clamp(dot(n, e), 0.0, 1.0), 6.3), 0.0, 1.0);
    float strength = u_psc[29].x * (1.0 - exp(-gap * slant * e.y)) * (1.0 - smoothstep(121.0, 648.0, range)) *
                     (1.0 - grazing) * u_viewRect.w;
    vec3 tilt = n - vec3(0.0, 1.0, 0.0);
    vec2 moved = strength * vec2(dot(tilt, normalize(-dx)), dot(tilt, normalize(-dy)));
    vec2 inside = min(uv, vec2_splat(1.0) - uv) * u_viewRect.zw;
    moved *= smoothstep(0.0, length(moved) + 1.0, min(inside.x, inside.y));
    vec2 there = uv + moved * u_viewTexel.xy;
    float behind = dot(texture2D(s_seaDepth, there).rgb, vec3(1.0, 1.0 / 255.0, 1.0 / 65025.0)) * u_seaFx[0].w;
    float depth = range / slant;
    // The look there, and how far under the water's surface what it meets lies.
    vec3 look = e + dx * moved.x + dy * moved.y;
    if (behind * slant * look.y - toEye.y <= 0.0 || behind <= depth || behind > 0.99 * u_seaFx[0].w)
        return uv;
    gap = behind - depth;
    return there;
}

// The place's shallows, `way` metres of water along the look `e` ahead of a floor: `through`, the light each channel
// lets through, and the share of the pixel they hold. The way is the refracted one (Snell, water's index 4/3), and a
// bend above 1 shortens it further at a slant. The share fades with the depth, towards the horizon and where the
// screen's straight ray lands far beside the water it entered, so its floor is another place's.
float seaShallows(float way, vec3 e, out vec3 through)
{
    through = vec3_splat(0.0);
    float depth = way * e.y, limit = u_psc[27].w;
    if (depth >= limit || e.y <= 0.0)
        return 0.0;
    vec3 loss = u_psc[27].rgb;
    float up = e.y * e.y, slant = max(u_psc[28].w, 1.0);
    float refracted = depth * inversesqrt(1.0 - 0.5625 * (1.0 - up));
    through = exp2(-loss * (mix(way, refracted, min(u_psc[28].w, 1.0)) / mix(slant, 1.0, up)));
    float reach = max(16.0, 3.2 / min(loss.r, min(loss.g, loss.b)));
    float farthest = min(limit * limit * slant, reach * reach);
    float beside = way * way - depth * depth;
    return (1.0 - smoothstep(0.012 * farthest, 0.38 * farthest, beside)) *
           (1.0 - smoothstep(0.55 * limit, limit, depth)) * smoothstep(0.045, 0.28, e.y * slant);
}

// The water look: (the scene behind times its weight + the body in the depth's colour) times the water's brightness
// and the material's (1 - roughness, the foam's and the distance's added), the sky over it by the reflection's weight,
// the glare (widened by `variance`: the normal's change across the pixel, which keeps the highlight's size steady,
// not the sub-pixel slopes' variance, which spread the sun into white patches over a fresh breeze), the whitecaps;
// beyond the near sea a flat sea's reflection takes over. Returns the linear colour times the exposure; `slant` metres of
// the look go with one of the view depth `gap`; `floorDepth`
// the water's over the sea floor and `at` the place in the world (seaFloorColour); `behind` the weight of the scene behind, `body` the water's own
// colour, `hue` the share of `behind` each channel comes through with, `scene` the reflected objects in it (rgb their light as the colour holds it, a their share of it). `nearLight`
// .. `flatScene`, `close`: seaReflections. `clouds` the share of the sun the clouds let through: all of the glare is
// the sun's, FX_SEA_SUN of the light in the water and on its foam.
// `white`: the light a white matte surface on the water gives back. The hours' foam colours are unlit and the same at
// noon and by night: no foam is brighter than it.
#define FX_SEA_SUN 0.75
vec3 seaLook(vec3 n, vec3 e, vec3 nearLight, vec4 nearScene, float close, vec3 flatLight, vec4 flatScene, float variance, float gap, float slant, float range, vec2 floorDepth, vec2 at, float foam,
             float foamRoughness, float shore, vec3 breaker, float clouds, vec3 white, out float behind, out vec3 hue, out vec3 body, out vec4 scene)
{
    scene = vec4_splat(0.0);
    hue = vec3_splat(1.0);
    float exposure = u_seaFx[0].x;
    // The water behind the surface (view depth); none captured: deep. The body's colour goes from the shallow colour
    // to the deep one by the sea floor's depth (a map of the place's seabed models, not the scene's depth, which also
    // holds hulls and fish).
    vec3 colour = mix(u_psc[16].rgb, u_psc[8].rgb, seaFloorColour(floorDepth, at));
    float thickness = gap >= 0.0 ? gap : 1.0e4;
    float opacityDepth = pow(clamp(thickness / max(u_psc[14].z, 0.001), 0.0, 1.0), max(u_psc[14].w, 0.001));
    float opacity = clamp(mix(u_psc[14].y, u_psc[14].x, opacityDepth) * smoothstep(0.0, max(u_psc[15].w, 0.001),
                                                                                         thickness), 0.0, 1.0);
    float absorbed = 1.0 - exp(-thickness * max(u_psc[15].z, 0.0));
    // A scene behind the surface of a sea seen from above lies under the water (the floor): all of the clear water's
    // share of it shows and the water's brightness does not dim it; otherwise the game's refraction brightness 0.21.
    bool submerged = gap >= 0.0 && e.y > 0.0;
    float sceneWeight = ((submerged ? 1.0 : 0.21) * (1.0 - opacity) + (1.0 - absorbed) * opacity) * (1.0 - opacity);
    float given = opacity + absorbed * opacity * (1.0 - opacity);
    if (u_psc[26].w > 0.5)
    {
        // The clear water: what does not come through is the water's own light, none over a floor right under the
        // surface.
        float way = thickness * slant;
        sceneWeight = submerged ? (1.0 - opacity) * exp(-way * max(u_psc[15].z, 0.0)) : 0.0;
        vec3 through = vec3_splat(sceneWeight);
        if (submerged)
        {
            vec3 clear;
            float shallows = seaShallows(way, e, clear);
            through = mix(through, clear, shallows);
            colour = mix(colour, u_psc[28].rgb, shallows);
        }
        sceneWeight = max(through.r, max(through.g, through.b));
        hue = through / max(sceneWeight, 1.0e-4);
        colour *= (1.0 - through) * (submerged ? smoothstep(0.0, 0.3, way) : 1.0);
        given = 1.0;
    }
    float lit = mix(1.0, clouds, FX_SEA_SUN);
    body = colour * given * exposure * mix(1.0, u_seaFx[3].x, u_psc[5].x) * lit;

    // The far water's added roughness, between 1200 and 7000 of the game's simulation units (0.36 m each).
    float far = smoothstep(432.0, 2520.0, range);
    float material = 1.0 - clamp(foamRoughness + 0.22 * far, 0.04, 1.0);
    float brightness = seaBodyGain(material);
    vec3 color = body * brightness;
    behind = submerged ? sceneWeight : sceneWeight * brightness;
    float intensity = u_psc[9].w;
    if (intensity > 0.0)
    {
        float cosine = clamp(dot(seaReflectingNormal(n), e), 0.0, 1.0);
        vec2 ends = clamp(u_psc[11].xy, 0.0, 1.0) * material;
        float gain = intensity * mix(1.0, 0.35, far);
        float weight = clamp(seaLookReflectionWeight(cosine, ends.x, ends.y) * gain, 0.0, 1.0), objects = weight;
        if (u_psc[29].y > 0.5)
            objects = mix(weight, max(weight, clamp(seaNearObjects(cosine, ends.x, ends.y) * gain, 0.0, 1.0)), close);
        // The sky at the one weight, the objects in front of it (nearScene) at theirs.
        float taken = mix(weight, objects, clamp(nearScene.a, 0.0, 1.0));
        scene = nearScene * objects;
        color = color * (1.0 - taken) + (nearLight - nearScene.rgb) * weight + scene.rgb;
        behind *= 1.0 - taken;
    }
    if (u_seaFx[0].z > 0.5)
        color += seaLookGlare(n, e, variance) * material * clouds;
    // The whitecaps: the hour's foam colour times the material brightness.
    color = mix(color, min(u_psc[4].rgb * material * exposure * lit, white), foam);
    behind *= 1.0 - foam;
    // The surf's foam over both (its colour unlit by the material: the breakers').
    color = mix(color, min(breaker * exposure * lit, white), shore);
    behind *= 1.0 - shore;
    scene *= (1.0 - foam) * (1.0 - shore);

    float horizon = seaFlatShare(range);
    if (horizon > 0.0)
    {
        float calm = 1.0 - clamp(SEA_WATER_ROUGHNESS, 0.04, 1.0);
        vec3 flatColor = body * seaBodyGain(calm);
        float flatBehind = submerged ? sceneWeight : sceneWeight * seaBodyGain(calm);
        if (intensity > 0.0)
        {
            float weight = clamp(seaLookReflectionWeight(abs(e.y), clamp(u_psc[11].x, 0.0, 1.0),
                                                         clamp(u_psc[11].y, 0.0, 1.0)) * calm * intensity, 0.0, 1.0);
            flatColor = mix(flatColor, flatLight, weight);
            flatScene *= weight;
            flatBehind *= 1.0 - weight;
        }
        color = mix(color, flatColor, horizon);
        behind = mix(behind, flatBehind, horizon);
        scene = mix(scene, flatScene, horizon);
    }
    return color;
}

// The waves' summed slopes, read `bias` mip levels above the pixel's own. The reflections are bent by the wider slopes: a
// ray sent by one sample of the finest waves lands on a part of the ship far from its neighbours' and on another one in
// the next frame, so the reflected hull falls apart into flickering dots. What the wider slopes leave out, their change
// across the pixel, still blurs the reflection; the light and the glare keep the finest ones.
#define SEA_REFLECTION_BIAS 3.0
vec2 seaWaveSlope(vec2 still, vec4 tiles, vec4 tiling, float bias)
{
    vec2 slope = vec2_splat(0.0);
    if (u_psc[1].w > 0.0)
        slope += texture2DBias(s_tex4, still * u_psc[1].z + u_psc[1].xy, bias).xy;
    if (u_psc[2].w > 0.0 && u_psc[9].y > 0.5)
        slope += seaMainSlope(texture2DBias(s_cube0, tiles.xy, bias).xy, texture2DBias(s_cube0, tiles.zw, bias).xy, tiling);
    else if (u_psc[2].w > 0.0)
        slope += texture2DBias(s_cube0, still * u_psc[2].z + u_psc[2].xy, bias).xy;
    if (u_psc[3].w > 0.0)
        slope += texture2DBias(s_cube1, still * u_psc[3].z + u_psc[3].xy, bias).xy;
    return slope;
}

void main()
{
    vec2 still = v_texcoord0.xy;
    vec2 slope = seaWaveSlope(still, v_texcoord2, v_texcoord3, 0.0);
    vec2 wide = seaWaveSlope(still, v_texcoord2, v_texcoord3, SEA_REFLECTION_BIAS);
    // The shore (sea_surface.sh seaSurfDisplace): the FFT slopes' share over the surf band and in the calm strips
    // (v_texcoord0.z), the breaking waves' own slope (v_texcoord1.w, v_foam.y).
    slope = slope * v_texcoord0.z + vec2(v_texcoord1.w, v_foam.y);
    wide = wide * v_texcoord0.z + vec2(v_texcoord1.w, v_foam.y);
    vec2 wake = seaWake(v_texcoord4.zw); // x foam, y calm
    // The wake's churned water damps the waves' slopes.
    slope *= 1.0 - 0.6 * wake.y;
    wide *= 1.0 - 0.6 * wake.y;
    // The ship wake: its waves' slope joins the sea's before the normal is made.
    vec4 ship = seaShipWake(v_texcoord4.zw);
    slope += ship.xy;
    wide += ship.xy;
    // Near the eye the ships' foam patches come from their detail square (the coarse texels blur them to a haze),
    // with how young their foam is and the bubbles under them; the coarse square's foam counts as fresh.
    vec4 detail = seaShipFoamDetail(v_texcoord4.zw, v_fog.x);
    ship.z = mix(ship.z, detail.z, detail.w);
    float shipFresh = mix(1.0, detail.z > 1.0e-3 ? clamp(detail.y / detail.z, 0.0, 1.0) : 1.0, detail.w);
    float shipBubbles = detail.x * detail.w;

    // The normal: the summed slope compressed (SEA_SLOPE_COMPRESSION) before it lights, reflects and glints.
    vec2 lit = slope / (1.0 + SEA_SLOPE_COMPRESSION * length(slope));
    vec3 n = normalize(vec3(-lit.x, 1.0, -lit.y));
    vec3 e = normalize(v_texcoord1.xyz);
    // The reflection is judged where its colour is read: along the ray a still surface reflects, from the mirrored
    // camera (the mirror's and the cube's point) to the still water this pixel's camera ray meets (u_psc[9].z the
    // camera's height over it; none met: the scene's far plane). Judged towards the drawn, wave-displaced point
    // instead, the decisions slid over the reflection whenever the camera rose or fell.
    float reach = min(u_psc[9].z / max(e.y, 1.0e-4), u_seaFx[0].w);
    // The reflections come first, while the program holds the least besides.
    vec3 dn = dFdx(n), dm = dFdy(n);
    float variance = 0.5 * (dot(dn, dn) + dot(dm, dm));
    wide /= 1.0 + SEA_SLOPE_COMPRESSION * length(wide);
    vec3 bent = normalize(vec3(-wide.x, 1.0, -wide.y));
    vec3 bentX = dFdx(bent), bentY = dFdy(bent);
    float turned = 0.5 * (dot(bentX, bentX) + dot(bentY, bentY));
    vec3 nearLight, flatLight;
    vec4 nearScene, flatScene;
    float land, close;
    seaReflections(bent, e, reach, turned, length(v_texcoord1.xz), nearLight, nearScene, flatLight, flatScene, land, close);
    float gap = -1.0;
    if (u_seaFx[0].y > 0.5 || u_seaFx[3].w > 0.5)
    {
        vec3 packed = texture2D(s_seaDepth, gl_FragCoord.xy * u_viewTexel.xy).rgb;
        float behind = dot(packed, vec3(1.0, 1.0 / 255.0, 1.0 / 65025.0)) * u_seaFx[0].w;
        gap = behind - v_fog.z;
        // A floor level with the water: the capture's rounding, not a thing in front.
        if (gap < 0.0 && gap > -0.02)
            gap = 0.0;
    }
    // What shows through the water, bent by its waves, where the look mixes the scene itself; the soft edge keeps the
    // straight gap.
    float slant = v_fog.x / max(v_fog.z, 0.001), through = gap;
    vec2 sceneAt = gl_FragCoord.xy * u_viewTexel.xy;
    if (u_seaFx[6].x > 0.5)
        sceneAt = seaRefracted(sceneAt, n, v_texcoord1.xyz, dFdx(e), dFdy(e), slant, through);
    float foamRoughness;
    // No whitecaps in the calm strips (v_texcoord0.w).
    float foam = seaWhitecaps(still, v_texcoord2, vec3(v_foam.zw, seaFoamCoarse(still)), dFdx(still) * u_psc[0].w,
                              dFdy(still) * u_psc[0].w, foamRoughness) * v_texcoord0.w;
    vec4 r0;
    vec3 water;
    vec4 scene; // the reflected objects (seaLook), kept out of r0 until the fog is laid (seaFinish)
    vec3 hue;   // of the scene behind the water, seen through it
    float clouds = fxCloudShade(-v_texcoord1.xyz);
    vec3 sunlight = u_seaWake[2].rgb * clouds; // on the level water
    vec3 above = fxSceneToTone(textureCube(s_cube3, vec3(0.0, 1.0, 0.0)).rgb); // the sky's light straight above
    {
        // The surf's foam outside the calm strips (v_texcoord0.w), lit by its relief; its cover roughens the water as
        // the whitecaps' does.
        float shoreHeight;
        float shore = seaSurfFoam(v_normal.zw, dFdx(v_normal.zw), dFdy(v_normal.zw), v_position, v_normal.xy, shoreHeight) *
                      v_texcoord0.w;
        vec3 breaker = u_psc[24].rgb;
        if (u_psc[20].w != 0.0)
            breaker *= seaShoreFoamLight(n, vec3(v_texcoord4.z, v_fog.w, v_texcoord4.w), shoreHeight);
        if (shore > 0.0)
            foamRoughness = mix(SEA_WATER_ROUGHNESS, u_psc[4].w, 1.0 - (1.0 - foam) * (1.0 - shore));
        float behind;
        vec3 body;
        vec3 color = seaLook(n, e, nearLight, nearScene, close, flatLight, flatScene, variance, through, slant, length(v_texcoord1.xz), v_texcoord4.xy,
                             v_texcoord4.zw + u_psc[5].zw, foam, foamRoughness, shore, breaker, clouds, above + 3.1831 * sunlight, behind, hue, body, scene);
        // The ship wake's crest foam outside the calm strips: through the lace pattern where the surf is drawn, the
        // whitecaps' elsewhere (the ships' foam patches through their own), at the hour's opacity, in the hour's
        // fresh foam colour (unlit by the material). The patches' foam is a pigment instead: from the hour's old
        // colour to its fresh one as it is younger, lit by the sky above and the sun on the level sea (10 / pi of it,
        // a lit matte surface); the bubbles under it tint the water behind, less seen at a grazing look.
        vec3 shipColor = u_seaWake[4].rgb * u_seaFx[0].x;
        if (u_seaWake[5].w > 0.5)
        {
            shipColor = mix(u_seaWake[10].rgb, u_seaWake[4].rgb, shipFresh) * (above + 3.1831 * sunlight);
            float bubbles = clamp(shipBubbles * u_seaWake[4].w * u_seaWake[10].w, 0.0, 1.0) *
                            mix(0.46, 1.0, clamp(dot(n, e), 0.0, 1.0)) * 0.72 * v_texcoord0.w;
            color = mix(color, shipColor * vec3(0.26, 0.49, 0.58), bubbles);
            behind *= 1.0 - bubbles;
            scene *= 1.0 - bubbles;
        }
        if (ship.z > 0.0 && u_seaWake[4].w > 0.0)
        {
            vec2 uv = seaShipFoamUv(v_texcoord4.zw);
            vec2 dx = dFdx(v_texcoord4.zw) * u_seaWake[5].z, dy = dFdy(v_texcoord4.zw) * u_seaWake[5].z;
            float pattern;
            if (u_seaWake[5].w > 0.5)
                pattern = 1.0;
            else if (u_psc[25].w > 0.5)
                pattern = texture2DGrad(s_seaLace, uv, dx, dy).r;
            else
                pattern = texture2DGrad(s_tex0, uv, dx, dy).r;
            float crest = clamp(clamp(ship.z, 0.0, 1.0) * clamp(pattern, 0.0, 1.0) * u_seaWake[4].w, 0.0, 1.0) *
                          v_texcoord0.w;
            color = mix(color, shipColor, crest);
            behind *= 1.0 - crest;
            scene *= 1.0 - crest;
        }
        // A game's swash: the foam sheet the water carries up the shore's ground and back, and its rim at the
        // waterline, over everything else on the water. Its pigment is lit as the patches' is, by the sky above and
        // the sun on its relief (the sheet's coverage as a height), its normal mostly turned up.
        vec3 at = vec3(v_texcoord4.z, v_fog.w, v_texcoord4.w);
        vec3 atDx = dFdx(at), atDy = dFdy(at);
        float swash = seaSwash(v_texcoord4.zw, v_fog.w + u_psc[9].z, v_fog.x,
                               max(length(atDx.xz), length(atDy.xz)), v_position.zw, u_psc[24].w);
        vec2 swashGradient = vec2(dFdx(swash), dFdy(swash)) * 0.045 * u_seaSwash[3].w;
        if (swash > 0.0)
        {
            vec3 relief = seaReliefNormal(normalize(mix(n, vec3(0.0, 1.0, 0.0), 0.82)), atDx, atDy, swashGradient, 1.0);
            vec3 l = u_seaFx[1].xyz;
            vec3 sun = sunlight * (max(dot(relief, l), 0.0) / max(l.y, 1.0e-3));
            vec3 swashColor = u_seaSwash[3].rgb * (above + 3.1831 * sun);
            float cover = clamp(swash, 0.0, 1.0);
            color = mix(color, swashColor, cover);
            behind *= 1.0 - cover;
            scene *= 1.0 - cover;
        }
        r0 = vec4(fxEncode(fxSceneCompress(max(color - scene.rgb, vec3_splat(0.0)))), behind);
        water = fxEncode(fxCompressHdr(body * seaBodyGain(1.0)));
    }
    if (wake.x > 0.0)
    {
        // The churned water of a hull: pale aerated water under a lace of foam. The lace is the foam texture read at
        // two scales (it repeats with the texture, every 10 m; the trail's patches and its ageing are what vary
        // along a wake), lit by the sky above and the sun (sea_wakes_math.sh).
        vec2 foam_uv = seaWakeFoamUv(v_texcoord4.zw);
        vec2 fine_uv = vec2(seaFoamFine(foam_uv.y, 0.37), seaFoamFine(foam_uv.x, 0.11));
        float fine = dot(texture2D(s_tex1, fine_uv).rgb, vec3(0.3, 0.5, 0.2));
        float streak = dot(texture2D(s_tex1, foam_uv).rgb, vec3(0.3, 0.5, 0.2));
        streak = clamp((0.55 * streak + 0.45 * fine - 0.15) / 0.6, 0.0, 1.0);
        float lace = seaWakeLace(streak, wake.x);
        float aerated = seaWakeAerated(wake.x);
        float above_grey = dot(above, vec3(0.3, 0.5, 0.2));
        vec3 sun = sunlight;
        vec3 white = vec3(seaFoamLight(above.r, above_grey, sun.r), seaFoamLight(above.g, above_grey, sun.g),
                          seaFoamLight(above.b, above_grey, sun.b));
        // The aerated water: the water's own colour, paler, never brighter than the foam on it.
        r0.rgb = mix(r0.rgb, fxSceneFromTone(min(mix(water * 1.6 + 0.25 * white, white, 0.25), white)), aerated);
        r0.rgb = mix(r0.rgb, fxSceneFromTone(white * (0.8 + 0.2 * streak)), lace);
        r0.a *= (1.0 - aerated) * (1.0 - lace);
        scene *= (1.0 - aerated) * (1.0 - lace);
    }

    gl_FragColor = seaFinish(clamp(r0, 0.0, 1.0), land, scene);
    if (u_seaFx[6].x > 0.5)
    {
        // The water mixes the scene behind it in linear light, as the game's colours expect: the blend of the encoded
        // picture (destination * alpha) brightens the water's own colour wherever it is not black.
        vec3 scene = fxSceneExpand(fxDecode(texture2D(s_seaScene, sceneAt).rgb));
        vec3 mixed = fxSceneExpand(fxDecode(gl_FragColor.rgb)) + gl_FragColor.a * hue * scene;
        if (u_seaFx[0].y > 0.5)
            mixed = mix(scene, mixed, gap < 0.0 ? 1.0 : clamp(gap * u_seaFx[2].w, 0.0, 1.0));
        gl_FragColor = vec4(fxEncode(fxSceneCompress(mixed)), 0.0);
    }
    else if (u_seaFx[0].y > 0.5)
    {
        // Fading to the scene keeps destination * 1.
        float edge = gap < 0.0 ? 1.0 : clamp(gap * u_seaFx[2].w, 0.0, 1.0);
        gl_FragColor.rgb *= edge;
        gl_FragColor.a = 1.0 - edge * (1.0 - gl_FragColor.a);
    }
}
