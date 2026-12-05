$input v_texcoord0, v_texcoord1, v_texcoord2, v_texcoord3, v_texcoord4, v_fog, v_foam, v_position, v_normal
// The sea's pixel program (technique Sea2 of src/techniques/weather/sea.fx, blended source + destination * alpha: the
// alpha is how much of the scene behind the water shows through). Lit from the wave field's slopes per pixel:
// - filtered slopes (LEAN mapping, Olano and Baker 2010): each cascade's texture holds the mean slope and mean square
//   slope per level (src/libs/sea, PackSlopeMoments); the normal follows the mean of what the pixel covers and the
//   variance it hides widens the sun's highlight (Bruneton, Neyret and Holzschuch 2010), so detail too fine for a
//   pixel becomes roughness instead of flicker;
// - Schlick's Fresnel term with the game's Sea.Frenel, averaged over the hidden slopes; reflection of the scene
//   (seaReflected: the mirror, else the cube s_cube3) along the mean normal, never below the horizon (the cube's lower
//   face is never drawn above water; a ray reflected downwards meets the sea again, whose colour at the horizon the
//   side faces hold);
// - the body of the water in the game's colour (Sea2.WaterColor), its transparency by the view's slant
//   (Sea2.Attenuation, Transparency) and by the depth behind it (the scene distance capture, s_seaDepth);
// - the sun's or moon's glint: a GGX microfacet lobe (Walter et al. 2007) whose roughness is the hidden slope
//   variance and the light's disc, in the sun's colour, or the moon's disc reflected as the game draws it into its
//   sun road cube (s_cube2): the moon's road peaks at the disc's own colour;
// - soft edges, the hulls' wakes (sea_wakes.sh); a game's FFT ship wake (sea_wakes.sh seaShipWake): its waves' slope
//   and its crest and contact foam;
// - whitecaps (a game's FFT settings' sea, src/libs/sea ocean_foam): the foam the worker accumulated where the main
//   cascade's surface is squeezed (v_foam.z), drawn above the settings' cutoff, through its foam pattern's
//   red channel, faded with the distance (v_foam.w), at the hour's opacity, in the hour's foam colour darkened by
//   the foam's roughness (its material brightness, 1 - roughness), over the water and what shows through it;
//   with the foam on the long waves' breaking crests (the coarsest cascade's) drawn alike, but not faded.
// A game's FFT settings with a water look (u_psc[9].x = 1) replace the body, reflection and glint with the look
// those settings describe (seaLook below), in linear scene units like its lit materials, compressed into the picture as they are.
#define FF_SCENE_ENCODED 1 // the water look writes the picture's encoding itself
#include "port_ps.sh"
#include "fx_common.sh"
#include "fx_tonemap.sh"
#include "sea_wakes.sh"
#include "sea_optics.sh"
#include "sea_noise.sh"
SAMPLER2D(s_tex0, 0);     // the whitecaps' foam pattern (a game's weather\\sea\\foam_pattern.dds)
SAMPLER2D(s_tex1, 1);     // the game's foam texture (weather\\sea\\pena\\pena.tga): the wakes
SAMPLER2D(s_tex4, 4);     // cascade 0's slope moments (stage 4; the shim names units by their usual stage kind)
SAMPLER2D(s_cube0, 5);    // cascade 1's (stage 5)
SAMPLER2D(s_cube1, 6);    // cascade 2's (stage 6)
SAMPLERCUBE(s_cube2, 7);  // the game's sun road cube (stage 2): the moon's colour
SAMPLERCUBE(s_cube3, 11); // the scene reflected (stage 3)
SAMPLER2D(s_seaDepth, 14);
SAMPLER2D(s_seaScene, 8); // the scene's colour behind the water (u_seaFx[6].x), as the picture holds it
SAMPLER2D(s_seaLace, 9);  // the surf foam's lace pattern (u_psc[25].w; a game's weather\\sea\\foam_pattern2.dds)
SAMPLERCUBE(s_seaReflection, 10); // s_cube3's depth along each face's axis (u_seaFx[6].z), packed as s_seaDepth
SAMPLER2D(s_vtex, 13);    // the wave field's samples (sea_surface.sh): the whitecaps' foam in the main cascade's .w
SAMPLER2D(s_seaMirror, 3); // the sea's mirror (u_seaFx[11].x): the scene from the camera mirrored in the still water
// [0] y: soft edges, z: glint (each 0 or 1), w: far plane of the packed scene distance
// [1] xyz: towards the sun or moon (world), w: the square of its disc's half size (tangent of the angle to the edge)
// [2] x: the sun glint's strength, w: 1 / edge depth (metres)
// [3] rgb: current game water colour, w: extinction per metre (0 disables turbidity).
// [4] xyz: actual shim camera forward (row-vector view third column).
// [5] rgb: the sun's light, w: 1 when the light is the sun (else the moon, in the colour of the sun road cube).
// [6] x: 1 when s_seaScene holds the scene behind the water (the water look then mixes it in linear light), z: 1 when
// s_seaReflection holds the reflection's depth, w: the far plane of its packing.
// The water look: [0].x the exposure; [2].yz, [4].w the sun's or moon's light (linear, times the exposure and the
// share of the sun the sky shows).
// [7..10] the mirror's rows: a direction d from the mirrored camera lands at clip (dot([7], (d, 1)), .. [10]);
// [11] x 1: s_seaMirror holds the mirror, yz the share of its half width and height it fades out over (its rows run
// top down on every backend: the shim draws a target turned over where the origin is at the bottom).
uniform vec4 u_seaFx[12];
// u_psc (src/libs/sea/src/sea.cpp): [0] whitecaps: x the hour's opacity (0: none), y cutoff, z softness, w the
// pattern's repeats per metre; [1..3] cascade 0..2: xy the slope coordinate of the mesh's origin, z the slope
// coordinates per metre (1 / patch), w < 0: no such cascade; [4] rgb the hour's foam colour (linear), w its
// roughness; [5] rgb Sea2.WaterColor, w Reflection; [6] rgb Sea2.SkyColor, w Transparency; [7] x Sea2.Attenuation,
// y Fresnel reflectance at normal incidence, zw the foam pattern's coordinate of the mesh's origin.
// The water look (a game's FFT settings, the hour's appearance): [8] rgb the deep colour, w the water's brightness;
// [9] x 1: the water look (0: the keys above), y 1: the main cascade sampled twice and warped (v_texcoord2: its
// two slope coordinates, v_texcoord3: the warp's derivatives; sea_surface.sh seaMainCascade), z the camera's height
// over the still water (the reflection cube is drawn from its mirror image below), w the reflection's intensity; [10] the reflection's
// clarity, distortion, sky brightness, Fresnel power; [11] its facing and grazing weights, brightness limit, w the far
// flat sea's strength; [12] the sun's glare intensity, sharpness, limit, w the far flat sea's end; [13] the moon's, w
// its start; [14] the opacity deep, shallow, its depth and curve; [15] x the colour's fade towards the deep (metres),
// z the absorption per metre, w the shore's fade; [16] rgb the shallow colour, w the sea floor's depth of the deep
// colour.
// The surf's foam (a game's fft_shore_foam_*, seaSurfFoam): [17] the lace's intensity, cutoff, softness, the noise's
// scale; [18] its pattern size, lifetime, drift, distortion; [19] its band's near and far profile depth and their
// fades; [20] the phase offset, the front's offset and edge fade, the relief's normal strength; [21] the front's
// intensity, width, pattern size, speed; [22] the strength's variation: mask size, speed, minimum, maximum; [23] the
// surf's height, spacing, speed, w the clock (seconds, for the variation); [24] rgb the foam's colour (linear), w the
// clock's turn of the surf's phase (radians); [25] x the clock's whole turns (mod 4096), yz the surf map's centre
// (world x, z: the patterns' and noises' place is the world's, as the game hashes them), w 1: s_seaLace holds the lace
// (else the procedural noise).
// [26] x the share of a breaking crest the main cascade's foam shows on, over all of its samples (seaWhitecaps).

// Slope variance (per axis) of the ripples finer than the last cascade's samples, which no texture holds: keeps the
// glint of a calm sea from shrinking to a mirror's point.
#define SEA_RIPPLE_VARIANCE 0.0008
#define SEA_PI 3.14159265
#define SEA_TWO_PI 6.28318530718
// The moon's light in lobes of the calmest sea (above): 1 dims its road to a faint trace on a calm night's sea, 8 gives
// the road of the game's own sea (the sheet's night scene) without the broad saturated band of an unbounded lobe.
#define SEA_MOON_LOBES 8.0
// The water's own roughness, into which the foam's blends (the material brightness of the whitecaps' colour).
#define SEA_WATER_ROUGHNESS 0.24
// The water look's slope compression: the summed slope s lights as s / (1 + 1.33 |s|).
#define SEA_SLOPE_COMPRESSION 1.33
// The fixed-function finish (fog, alpha test); the technique has no vertex specular to add. Fog mode 5 (the scene's
// height fog, ff_finish.sh) reads the distance and height in v_fog; any other the sea's own fog factor (v_foam.x).
#define seaFinish(color) ffFinishWith(color, u_ffFs[1].w > 4.5 ? v_fog : vec4(v_foam.x, v_fog.yzw), v_texcoord0.xy, vec3_splat(0.0))

// Adds one cascade's moments: x, y the mean slope; z, w the variance of the slope along x and z.
void seaAddMoments(vec4 moments, inout vec4 sum)
{
    sum += vec4(moments.xy, max(moments.zw - moments.xy * moments.xy, 0.0));
}

// The main cascade's moments read at its two coordinates (sea_surface.sh seaMainCascade): the second's mean slope
// along the first's axes (rotated and scaled 0.83), both weighted and carried through the warp's derivatives; the
// variances weighted squared (the second's scaled 0.83 squared).
void seaAddMainMoments(vec4 first, vec4 second, vec4 warp, inout vec4 sum)
{
    vec2 m2 = vec2(0.73284836 * second.x + 0.38966059 * second.y, -0.38966059 * second.x + 0.73284836 * second.y);
    vec2 m = 0.77395730 * first.xy + 0.63323779 * m2;
    vec2 v1 = max(first.zw - first.xy * first.xy, 0.0);
    vec2 v2 = max(second.zw - second.xy * second.xy, 0.0) * 0.6889;
    sum.xy += vec2(m.x * (1.0 + warp.x) + m.y * warp.y, m.x * warp.z + m.y * (1.0 + warp.w));
    sum.zw += 0.59900990 * v1 + 0.40099010 * v2;
}

float seaSchlick(float f0, float cosine)
{
    float m = 1.0 - clamp(cosine, 0.0, 1.0);
    float m2 = m * m;
    return f0 + (1.0 - f0) * m2 * m2 * m;
}

// The mean of Schlick's (1 - cos)^5 over a pixel's slopes of deviation `sigma` along the view (Bruneton, Neyret and
// Holzschuch 2010, their fit).
float seaMeanFresnel(float cosine, float sigma)
{
    return pow(1.0 - clamp(cosine, 0.0, 1.0), 5.0 * exp(-2.69 * sigma)) / (1.0 + 22.7 * pow(sigma, 1.5));
}

// Smith's masking of the GGX distribution (alpha2 its roughness squared) for one direction.
float seaSmithG1(float cosine, float alpha2)
{
    return 2.0 * cosine / (cosine + sqrt(alpha2 + (1.0 - alpha2) * cosine * cosine));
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

// The scene reflected towards `dir` from the mirrored camera, as the picture holds it: the mirror where `dir` lands in
// its frame (it is drawn every frame at a fraction of the scene's size), faded out over its margin into the reflection
// cube (drawn from the same point by turns, a face 128 texels).
vec3 seaReflected(vec3 dir)
{
    vec3 cube = textureCube(s_cube3, dir).rgb;
    if (u_seaFx[11].x < 0.5)
        return cube;
    vec4 d = vec4(dir, 1.0);
    vec4 clip = vec4(dot(u_seaFx[7], d), dot(u_seaFx[8], d), dot(u_seaFx[9], d), dot(u_seaFx[10], d));
    if (clip.w <= 0.0)
        return cube;
    vec2 ndc = clip.xy / clip.w;
    vec2 inside = (1.0 - abs(ndc)) / max(u_seaFx[11].yz, vec2_splat(0.001));
    float weight = clamp(min(inside.x, inside.y), 0.0, 1.0);
    if (weight <= 0.0)
        return cube;
    vec2 uv = vec2(0.5 + 0.5 * ndc.x, 0.5 - 0.5 * ndc.y);
    // The mirrors are cleared to 0: a texel left so (the sky the whole scene's mirror leaves out) takes the cube. The
    // alpha the game's draws write is theirs (a texture's, a material's), not a coverage: it is not a weight.
    vec4 mirrored = texture2DLod(s_seaMirror, uv, 0.0);
    float drawn = step(0.5 / 255.0, max(max(mirrored.r, mirrored.g), max(mirrored.b, mirrored.a)));
    return mix(cube, mirrored.rgb, weight * weight * (3.0 - 2.0 * weight) * drawn);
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
        c += seaReflected(normalize(dir + radius * t)) + seaReflected(normalize(dir - radius * t));
        c += seaReflected(normalize(dir + radius * b)) + seaReflected(normalize(dir - radius * b));
        c *= 0.2;
    }
    return fxExpandLdr(fxDecode(c));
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

// How a cube surface relates to the water at `delta` from the capture point (`toward` its direction): x 1 when it
// stands behind the water point along `toward`, ramping in over one to two of the cube's texels (a surface in front
// of the water cannot be its reflection); y how far behind it stands over its own distance (0 for a surface touching
// the water: the waves do not distort it; 1 far away). The sky: (1, 1).
vec2 seaCubeKeep(vec4 surface, vec3 delta, vec3 toward)
{
    if (surface.w < 0.0)
        return vec2_splat(1.0);
    float texel = max(2.0 * surface.w / float(textureSize(s_seaReflection, 0).x), 0.01);
    float behind = dot(surface.xyz - delta, toward);
    float keep = clamp(behind / texel + 2.0, 0.0, 1.0);
    return vec2(keep * keep * (3.0 - 2.0 * keep),
                clamp((behind - 2.0 * texel) / max(length(surface.xyz), 0.001), 0.0, 1.0));
}

// The reflection with the cube's depth: the waves bend the ray of the still reflection (`stillRay` -> `dir`) only by
// how far behind the water what it shows stands, a bent ray that meets a surface in front of the water keeps the
// still one's, the sky comes from whichever ray met it; sky and objects each at the hour's strength.
vec3 seaLookDepthReflection(vec3 dir, vec3 stillRay, vec3 delta, float blur)
{
    vec3 toward = normalize(delta);
    vec4 straight = seaCubeSurface(toward);
    vec2 straightKeep = seaCubeKeep(straight, delta, toward);
    vec3 bend = dir - stillRay;
    vec3 ray = normalize(toward + (bend - toward * dot(bend, toward)) * straightKeep.y);
    ray.y = max(ray.y, 0.0);
    vec4 bent = seaCubeSurface(ray);
    float bentKeep = seaCubeKeep(bent, delta, toward).x;
    float bentObject = bent.w >= 0.0 ? bentKeep : 0.0;
    float straightObject = (straight.w >= 0.0 ? straightKeep.x : 0.0) * (1.0 - bentKeep);
    vec3 seen = seaLookSky(ray, blur);
    vec3 still = seaLookSky(toward, 0.0);
    vec3 sky = bent.w >= 0.0 && straight.w < 0.0 ? still : seen;
    return sky * (1.0 - clamp(bentObject + straightObject, 0.0, 1.0)) * max(u_psc[10].z, 0.0) +
           (seen * bentObject + still * straightObject) * max(u_psc[15].y, 0.0);
}

// The reflection along `dir` (`stillRay` the ray a still surface reflects; `delta` the water from the cube's capture
// point, the camera mirrored in the still water), never below the horizon. Its peak is eased under the hour's limit:
// above a knee at half the limit it follows knee (2 - knee / peak), which meets the limit as the peak grows.
vec3 seaLookReflection(vec3 dir, vec3 stillRay, vec3 delta)
{
    float blur = 0.06 * (1.0 - clamp(u_psc[10].x, 0.0, 1.0));
    vec3 light;
    if (u_seaFx[6].z > 0.5)
        light = seaLookDepthReflection(dir, stillRay, delta, blur);
    else
        light = seaLookSky(vec3(dir.x, max(dir.y, 0.0), dir.z), blur) * max(u_psc[10].z, 0.0);
    float knee = 0.5 * max(u_psc[11].z, 0.0) * u_seaFx[0].x;
    float peak = max(light.r, max(light.g, light.b));
    if (peak > knee)
    {
        float t = knee / peak;
        light *= t * (2.0 - t);
    }
    return light;
}

// The reflection's weight: from the facing weight to the grazing one along the hour's Fresnel curve.
float seaLookReflectionWeight(float cosine, float facing, float grazing)
{
    float fresnel = pow(1.0 - clamp(cosine, 0.0, 1.0), max(u_psc[10].w, 0.001));
    return mix(min(facing, grazing), grazing, fresnel);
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
// last `fade` metres down to the deep colour's depth; 1 (deep) where no floor is mapped.
float seaFloorColour(vec2 floorDepth)
{
    float deep = u_psc[16].w;
    float fade = u_psc[15].x;
    if (floorDepth.y <= 0.0 || deep <= 0.0 || fade <= 0.0)
        return 1.0;
    float end = max(deep, 0.001);
    float t = clamp((floorDepth.x - end) / min(max(fade, 0.001), end) + 1.0, 0.0, 1.0);
    return mix(1.0, t * t * (3.0 - 2.0 * t), floorDepth.y);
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

// The lace pattern at `uv` (footprint `dx`, `dy` per pixel): s_seaLace's red, or without one a product of two value
// noises. The footprint is the place's own: the pattern's place jumps with each wave, whose implicit derivatives would
// pick a mip that averages the lace's thin strands into grey.
float seaSurfLacePattern(vec2 uv, vec2 dx, vec2 dy)
{
    if (u_psc[25].w > 0.5)
        return texture2DGrad(s_seaLace, uv, dx, dy).r;
    return seaValueNoise(uv * 6.5) * seaValueNoise2(uv * 14.0).y;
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
float seaShoreFoamLight(vec3 n, vec3 position, float height)
{
    float strength = u_psc[20].w;
    vec3 dx = dFdx(position), dy = dFdy(position);
    vec2 gradient = vec2(dFdx(height), dFdy(height));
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
    vec3 l = u_seaFx[1].xyz;
    return (0.4 + 0.6 * max(dot(relief, l), 0.0)) / (0.4 + 0.6 * max(dot(n, l), 0.0));
}

// The water look: (the scene behind times its weight + the body in the depth's colour) times the water's brightness
// and the material's (1 - roughness, the foam's and the distance's added), the sky over it by the reflection's weight,
// the glare (widened by `variance`: the normal's change across the pixel, which keeps the highlight's size steady,
// not the sub-pixel slopes' variance, which spread the sun into white patches over a fresh breeze), the whitecaps;
// beyond the near sea a flat sea's reflection takes over. Returns the linear colour times the exposure; `floorDepth`
// the water's over the sea floor (seaFloorColour); `behind` the weight of the scene behind, `body` the water's own
// colour.
vec3 seaLook(vec3 n, vec3 e, vec3 delta, float variance, float gap, float range, vec2 floorDepth, float foam,
             float foamRoughness, float shore, vec3 breaker, out float behind, out vec3 body)
{
    float exposure = u_seaFx[0].x;
    // The water behind the surface (view depth); none captured: deep. The body's colour goes from the shallow colour
    // to the deep one by the sea floor's depth (a map of the place's seabed models, not the scene's depth, which also
    // holds hulls and fish).
    vec3 colour = mix(u_psc[16].rgb, u_psc[8].rgb, seaFloorColour(floorDepth));
    float thickness = gap >= 0.0 ? gap : 1.0e4;
    float opacityDepth = pow(clamp(thickness / max(u_psc[14].z, 0.001), 0.0, 1.0), max(u_psc[14].w, 0.001));
    float opacity = clamp(mix(u_psc[14].y, u_psc[14].x, opacityDepth) * smoothstep(0.0, max(u_psc[15].w, 0.001),
                                                                                         thickness), 0.0, 1.0);
    float absorbed = 1.0 - exp(-thickness * max(u_psc[15].z, 0.0));
    // A scene behind the surface of a sea seen from above lies under the water (the floor): all of the clear water's
    // share of it shows and the water's brightness does not dim it; otherwise the game's refraction brightness 0.21.
    bool submerged = gap >= 0.0 && e.y > 0.0;
    float sceneWeight = ((submerged ? 1.0 : 0.21) * (1.0 - opacity) + (1.0 - absorbed) * opacity) * (1.0 - opacity);
    body = colour * (opacity + absorbed * opacity * (1.0 - opacity)) * exposure;

    // The far water's added roughness, between 1200 and 7000 of the game's simulation units (0.36 m each).
    float far = smoothstep(432.0, 2520.0, range);
    float material = 1.0 - clamp(foamRoughness + 0.22 * far, 0.04, 1.0);
    float brightness = material * max(u_psc[8].w, 0.0);
    vec3 color = body * brightness;
    behind = submerged ? sceneWeight : sceneWeight * brightness;
    float intensity = u_psc[9].w;
    if (intensity > 0.0)
    {
        float distortion = max(u_psc[10].y, 0.0);
        vec3 rn = normalize(vec3(n.x * distortion, max(n.y, 0.001), n.z * distortion));
        float weight = seaLookReflectionWeight(dot(rn, e), clamp(u_psc[11].x, 0.0, 1.0) * material,
                                               clamp(u_psc[11].y, 0.0, 1.0) * material);
        weight = clamp(weight * intensity * mix(1.0, 0.35, far), 0.0, 1.0);
        color = mix(color, seaLookReflection(reflect(-e, rn), vec3(-e.x, e.y, -e.z), delta), weight);
        behind *= 1.0 - weight;
    }
    if (u_seaFx[0].z > 0.5)
        color += seaLookGlare(n, e, variance) * material;
    // The whitecaps: the hour's foam colour times the material brightness.
    color = mix(color, u_psc[4].rgb * material * exposure, foam);
    behind *= 1.0 - foam;
    // The surf's foam over both (its colour unlit by the material: the breakers').
    color = mix(color, breaker * exposure, shore);
    behind *= 1.0 - shore;

    float horizon = clamp(u_psc[11].w, 0.0, 1.0) * smoothstep(u_psc[13].w, max(u_psc[12].w, u_psc[13].w + 1.0), range);
    if (horizon > 0.0)
    {
        float calm = 1.0 - clamp(SEA_WATER_ROUGHNESS, 0.04, 1.0);
        vec3 flatColor = body * calm * max(u_psc[8].w, 0.0);
        float flatBehind = submerged ? sceneWeight : sceneWeight * calm * max(u_psc[8].w, 0.0);
        if (intensity > 0.0)
        {
            vec3 dir = vec3(-e.x, abs(e.y), -e.z);
            float weight = clamp(seaLookReflectionWeight(abs(e.y), clamp(u_psc[11].x, 0.0, 1.0),
                                                         clamp(u_psc[11].y, 0.0, 1.0)) * calm * intensity, 0.0, 1.0);
            flatColor = mix(flatColor, seaLookReflection(dir, dir, delta), weight);
            flatBehind *= 1.0 - weight;
        }
        color = mix(color, flatColor, horizon);
        behind = mix(behind, flatBehind, horizon);
    }
    return color;
}

// The game's own sea keys (Sea2): Schlick's Fresnel of Sea.Frenel over the reflected scene, the body in its water
// colour and transparency, the GGX glint, the turbidity; `water` the body's colour.
vec4 seaClassic(vec3 n, vec3 e, float nv, vec4 slope, float gap, float cover, float roughness, out vec3 water)
{
    float f0 = u_psc[7].y;
    // The hidden slopes tilt part of a pixel's water towards the eye: its mean Fresnel term at a grazing view is far
    // below the mean normal's (Bruneton et al. 2010's fit), so rough far water reads as water, not as a mirror of the
    // horizon. The variance that counts is the slopes' along the view.
    vec2 across = e.xz / max(length(e.xz), 0.001);
    float sigmaV = sqrt(slope.z * across.x * across.x + slope.w * across.y * across.y);
    float fresnel = f0 + (1.0 - f0) * seaMeanFresnel(nv, sigmaV);
    vec3 r = reflect(-e, n);
    r.y = max(r.y, 0.0);
    vec3 sky = seaReflected(r);
    // The slant's transparency: the game's 2^(-Attenuation / |view y|).
    float clear = exp2(-u_psc[7].x / max(abs(e.y), 0.01));
    water = u_psc[5].rgb * (1.0 - fresnel) * (1.0 - clear);
    vec4 r0 = vec4(fresnel * u_psc[5].w * u_psc[6].rgb * sky + water, (1.0 - fresnel) * clear * u_psc[6].w);

    if (u_seaFx[0].z > 0.5)
    {
        vec3 l = u_seaFx[1].xyz;
        float nl = dot(n, l);
        if (nl > 0.0)
        {
            vec3 h = normalize(l + e);
            float nh = max(dot(n, h), 0.0);
            float hv = max(dot(e, h), 0.01);
            // The light's disc widens the lobe: a direction to its edge turns the half vector by half its angle, and
            // the reflected solid angle is 4 (h.v) times the half vector's.
            float disc2 = u_seaFx[1].w;
            float alpha2 = slope.z + slope.w + disc2 / (4.0 * hv);
            float d = nh * nh * (alpha2 - 1.0) + 1.0;
            float ggx = alpha2 / (SEA_PI * d * d);
            float g = seaSmithG1(nl, alpha2) * seaSmithG1(nv, alpha2);
            if (u_seaFx[5].w > 0.5)
            {
                // The sun: its light over the lobe, far brighter than the screen where the facets mirror its disc.
                r0.rgb += ggx * g * seaSchlick(f0, hv) / (4.0 * nv) * u_seaFx[2].x * u_seaFx[5].rgb;
            }
            else
            {
                // The moon: its disc as the game draws it (the sun road cube at l), reflected. The screen clamps the
                // disc far below its real brightness, so its light is taken as SEA_MOON_LOBES lobes of the calmest
                // sea: where the facets mirror it the road shows the disc's own colour (never brighter), and where the
                // slopes vary more the same light spreads wider and dimmer (the lobe keeps its integral).
                float calm2 = 2.0 * SEA_RIPPLE_VARIANCE + disc2 / (4.0 * hv);
                float road = ggx * g * SEA_PI * calm2 * SEA_MOON_LOBES;
                r0.rgb += min(road, 1.0) * textureCube(s_cube2, l).rgb;
            }
        }
    }
    if (u_seaFx[3].w > 0.0 && gap >= 0.0)
    {
        // View-z distance to ray distance; neither surface normal nor wave strength changes.
        float transmission = seaOpticalTransmission(gap, seaViewRayCos(e, u_seaFx[4].xyz), u_seaFx[3].w);
        // Only the transmitted fraction becomes water-colour scattering; reflection stays as calculated.
        float scattered = r0.a * (1.0 - transmission);
        r0.rgb += clamp(u_seaFx[3].rgb, 0.0, 1.0) * scattered;
        r0.a *= transmission;
    }
    if (cover > 0.0)
    {
        // The colour is linear; the water here is on the display's scale.
        vec3 whitecap = pow(max(u_psc[4].rgb * (1.0 - clamp(roughness, 0.04, 1.0)), vec3_splat(0.0)),
                            vec3_splat(1.0 / 2.2));
        r0.rgb = mix(r0.rgb, whitecap, cover);
        r0.a *= 1.0 - cover;
    }
    return r0;
}

void main()
{
    vec2 still = v_texcoord0.xy;
    vec4 slope = vec4(0.0, 0.0, SEA_RIPPLE_VARIANCE, SEA_RIPPLE_VARIANCE);
    if (u_psc[1].w > 0.0)
        seaAddMoments(texture2D(s_tex4, still * u_psc[1].z + u_psc[1].xy), slope);
    if (u_psc[2].w > 0.0 && u_psc[9].y > 0.5)
        seaAddMainMoments(texture2D(s_cube0, v_texcoord2.xy), texture2D(s_cube0, v_texcoord2.zw), v_texcoord3, slope);
    else if (u_psc[2].w > 0.0)
        seaAddMoments(texture2D(s_cube0, still * u_psc[2].z + u_psc[2].xy), slope);
    if (u_psc[3].w > 0.0)
        seaAddMoments(texture2D(s_cube1, still * u_psc[3].z + u_psc[3].xy), slope);
    // The shore (sea_surface.sh seaSurfDisplace): the FFT slopes' share over the surf band and in the calm strips
    // (v_texcoord0.z), the breaking waves' own slope (v_texcoord1.w, v_foam.y).
    slope.xy = slope.xy * v_texcoord0.z + vec2(v_texcoord1.w, v_foam.y);
    slope.zw = mix(vec2_splat(SEA_RIPPLE_VARIANCE), slope.zw, v_texcoord0.z * v_texcoord0.z);
    vec2 wake = seaWake(v_texcoord4.zw); // x foam, y calm
    // The wake's churned water damps the waves' slopes.
    slope *= vec4(vec2_splat(1.0 - 0.6 * wake.y), vec2_splat(1.0 - 0.8 * wake.y));
    // A game's FFT ship wake: its waves' slope joins the sea's before the normal is made.
    vec4 ship = seaShipWake(v_texcoord4.zw);
    slope.xy += ship.xy;

    // The water look's normal: the summed slope compressed (SEA_SLOPE_COMPRESSION) before it lights, reflects and
    // glints, so steep facets tilt less towards the sky and the sun.
    vec2 lit = slope.xy;
    if (u_psc[9].x > 0.5)
        lit *= 1.0 / (1.0 + SEA_SLOPE_COMPRESSION * length(lit));
    vec3 n = normalize(vec3(-lit.x, 1.0, -lit.y));
    vec3 e = normalize(v_texcoord1.xyz);
    float nv = max(dot(n, e), 0.001);
    float gap = -1.0;
    if (u_seaFx[0].y > 0.5 || u_seaFx[3].w > 0.0)
    {
        vec3 packed = texture2D(s_seaDepth, gl_FragCoord.xy * u_viewTexel.xy).rgb;
        float behind = dot(packed, vec3(1.0, 1.0 / 255.0, 1.0 / 65025.0)) * u_seaFx[0].w;
        gap = behind - v_fog.z;
    }
    float foamRoughness;
    // No whitecaps in the calm strips (v_texcoord0.w).
    float foam = seaWhitecaps(still, v_texcoord2, vec3(v_foam.zw, seaFoamCoarse(still)), dFdx(still) * u_psc[0].w,
                              dFdy(still) * u_psc[0].w, foamRoughness) * v_texcoord0.w;
    vec4 r0;
    vec3 water;
    if (u_psc[9].x > 0.5)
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
        vec3 dn = dFdx(n), dm = dFdy(n);
        // The water from the reflection cube's capture point (the camera mirrored in the still water).
        vec3 delta = vec3(-v_texcoord1.x, 2.0 * u_psc[9].z - v_texcoord1.y, -v_texcoord1.z);
        vec3 color = seaLook(n, e, delta, 0.5 * (dot(dn, dn) + dot(dm, dm)), gap, length(v_texcoord1.xz), v_texcoord4.xy,
                             foam, foamRoughness, shore, breaker, behind, body);
        // The ship wake's crest foam outside the calm strips: through the surf's lace pattern (the whitecaps' where
        // the game has none) at the hour's opacity, in the hour's fresh foam colour (unlit by the material).
        if (ship.z > 0.0 && u_seaWake[4].w > 0.0)
        {
            vec2 uv = seaShipFoamUv(v_texcoord4.zw);
            vec2 dx = dFdx(v_texcoord4.zw) * u_seaWake[5].z, dy = dFdy(v_texcoord4.zw) * u_seaWake[5].z;
            float pattern;
            if (u_psc[25].w > 0.5)
                pattern = texture2DGrad(s_seaLace, uv, dx, dy).r;
            else
                pattern = texture2DGrad(s_tex0, uv, dx, dy).r;
            float crest = clamp(clamp(ship.z, 0.0, 1.0) * clamp(pattern, 0.0, 1.0) * u_seaWake[4].w, 0.0, 1.0) *
                          v_texcoord0.w;
            color = mix(color, u_seaWake[4].rgb * u_seaFx[0].x, crest);
            behind *= 1.0 - crest;
        }
        r0 = vec4(fxEncode(fxCompressHdr(color)), behind);
        water = fxEncode(fxCompressHdr(body * max(u_psc[8].w, 0.0)));
    }
    else
    {
        r0 = seaClassic(n, e, nv, slope, gap, foam, foamRoughness, water);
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
        vec3 above = textureCube(s_cube3, vec3(0.0, 1.0, 0.0)).rgb;
        float above_grey = dot(above, vec3(0.3, 0.5, 0.2));
        vec3 sun = u_seaWake[2].rgb;
        vec3 white = vec3(seaFoamLight(above.r, above_grey, sun.r), seaFoamLight(above.g, above_grey, sun.g),
                          seaFoamLight(above.b, above_grey, sun.b));
        // The aerated water: the water's own colour, paler, never brighter than the foam on it.
        r0.rgb = mix(r0.rgb, min(mix(water * 1.6 + 0.25 * white, white, 0.25), white), aerated);
        r0.rgb = mix(r0.rgb, white * (0.8 + 0.2 * streak), lace);
        r0.a *= (1.0 - aerated) * (1.0 - lace);
    }

    gl_FragColor = seaFinish(clamp(r0, 0.0, 1.0));
    if (u_psc[9].x > 0.5 && u_seaFx[6].x > 0.5)
    {
        // The water look mixes the scene behind it in linear light, as the game's colours expect: the blend of
        // the encoded picture (destination * alpha) brightens the water's own colour wherever it is not black.
        vec3 scene = fxExpandLdr(fxDecode(texture2D(s_seaScene, gl_FragCoord.xy * u_viewTexel.xy).rgb));
        vec3 mixed = fxExpandLdr(fxDecode(gl_FragColor.rgb)) + gl_FragColor.a * scene;
        if (u_seaFx[0].y > 0.5)
            mixed = mix(scene, mixed, gap < 0.0 ? 1.0 : clamp(gap * u_seaFx[2].w, 0.0, 1.0));
        gl_FragColor = vec4(fxEncode(fxCompressHdr(mixed)), 0.0);
    }
    else if (u_seaFx[0].y > 0.5)
    {
        // Fading to the scene keeps destination * 1.
        float edge = gap < 0.0 ? 1.0 : clamp(gap * u_seaFx[2].w, 0.0, 1.0);
        gl_FragColor.rgb *= edge;
        gl_FragColor.a = 1.0 - edge * (1.0 - gl_FragColor.a);
    }
}
