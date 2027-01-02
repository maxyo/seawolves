$input v_color0, v_color1, v_texcoord0, v_texcoord1, v_texcoord2, v_texcoord3, v_texcoord4, v_fog, v_normal, v_position, v_matDiffuse, v_matAmbient
// The material programs: a game's own materials (renderer_bgfx/README.md, "Materials"), lit by the sun with its
// shadow, the point lights, the place's lamps with theirs and the ambient of the lit programs, in linear light, the sum
// times the scene's exposure compressed into the picture as the post chain expands it again (fxSceneCompress). Compiled
// only as the pbr families' variants (shaders/ff_programs.cmake), which define FX_FF_PBR and FX_LIGHT_SPECULAR.
// FX_FF_PAINT (a painted ground): its slots and roads (ff_painted.sh).
// FX_FF_LAYER (a layered material): the base and three layers blended by the mask, each its own albedo, rma and normal.
#define FX_FF_COVERAGE 1
#define FX_FF_PIXEL_LIGHTING 1
#define FX_LIGHT_PER_PIXEL 1
#define FX_LIGHT_HEMISPHERE 1
#define FX_LIGHT_POINT 1
#define FX_LIGHT_POINT_MAX 8
#define FF_SCENE_ENCODED 1 // its light is written in the picture's encoding below
#include "ff_finish.sh"
#include "fx_lighting.sh"
#include "fx_tonemap.sh"
#include "ff_volumes.sh"
#include "fx_common.sh"
#ifdef FX_FF_LAMPS
#include "ff_lamps.sh"
#endif
#ifdef FX_FF_INTERIOR
#include "ff_interior.sh"
#endif
#ifdef FX_FF_WET
#include "ff_wet.sh"
#endif
#include "ff_caustics.sh"
#include "ff_stage1.sh"
#ifdef FX_FF_LAYER
#include "ff_layers.sh"
#endif
#ifdef FX_FF_PAINT
#include "ff_painted.sh"
#endif
#if !defined(FX_FF_LAYER) && !defined(FX_FF_PAINT)
#define FF_PLAIN 1 // one set of maps: an emission, a tree or a puddle
#endif
#ifdef FX_FF_TERRAIN
#include "ff_terrain.sh"
#endif
#ifdef FX_FF_RIVER
#include "ff_river.sh"
#endif
#ifndef FX_FF_INTERIOR
// The outdoor surface data (Lighting::bind_surface_data): the shore's wetness history (darkening in layers 0-3, film
// in 4-7) at sixteen heights above the still level, one per channel.
SAMPLER2DARRAY(s_fxSurfaceData, 8);

// The history at `at` (0..1 over its square) on a cubic B-spline of its texels, from four bilinear reads: bilinear
// alone draws the wet edge, a step from one 25 cm texel to the next, as a staircase of scallops along the beach.
vec4 ffShoreHistory(vec2 at, float layer)
{
    vec2 size = vec2(textureSize(s_fxSurfaceData, 0).xy);
    vec2 t = at * size - 0.5;
    vec2 f = fract(t);
    vec2 i = t - f;
    vec2 f2 = f * f;
    vec2 f3 = f2 * f;
    vec2 w0 = (1.0 - 3.0 * f + 3.0 * f2 - f3) / 6.0;
    vec2 w1 = (4.0 - 6.0 * f2 + 3.0 * f3) / 6.0;
    vec2 w2 = (1.0 + 3.0 * f + 3.0 * f2 - 3.0 * f3) / 6.0;
    vec2 w3 = f3 / 6.0;
    vec2 g0 = w0 + w1;
    vec2 g1 = w2 + w3;
    vec2 c0 = (i - 0.5 + w1 / g0) / size;
    vec2 c1 = (i + 1.5 + w3 / g1) / size;
    return g0.y * (g0.x * texture2DArray(s_fxSurfaceData, vec3(c0.x, c0.y, layer)) +
                   g1.x * texture2DArray(s_fxSurfaceData, vec3(c1.x, c0.y, layer))) +
           g1.y * (g0.x * texture2DArray(s_fxSurfaceData, vec3(c0.x, c1.y, layer)) +
                   g1.x * texture2DArray(s_fxSurfaceData, vec3(c1.x, c1.y, layer)));
}
#endif

SAMPLER2D(s_tex0, 0); // the albedo (stage 0)
#ifdef FX_FF_LAYER
SAMPLER2D(s_fxLayerMask, 1);           // R, G, B: the weights of the r, g, b layers (second coordinates)
SAMPLER2DARRAY(s_fxLayerAlbedo, 2);    // the layers r, g, b of each kind
SAMPLER2DARRAY(s_fxLayerMaterial, 3);
#ifdef FX_LIGHT_NORMALMAP
SAMPLER2DARRAY(s_fxLayerNormal, 4);
#endif
SAMPLER2D(s_fxLayerStage1, 13); // the model's own stage 1 (unit 1 holds the mask), with u_fxPbr[0].w
// [0] the tiling of the base and of the layers r, g, b over the first texture coordinates
// [1] xyz 1 = layer r, g, b has its albedo
// [2] xyz 1 = layer r, g, b has its rma map; [3] its normal map (0: the base's shows through)
uniform vec4 u_fxLayer[4];
#else
SAMPLER2D(s_tex1, 1);       // the baked light on the second texture coordinates (stage 1), with u_fxPbr[0].w
#ifdef FF_PLAIN
SAMPLER2D(s_fxEmission, 2); // the emission (fx::kEmissionStage), with u_fxPbr[1].y
#ifdef FX_FF_WET
SAMPLER2D(s_fxPuddleMask, 3);   // a puddle's bed (R, first texture coordinates; fx::kPuddleMaskStage), u_fxPbr[1].z
SAMPLER2D(s_fxPuddleNormal, 4); // its water's normal map (second texture coordinates; fx::kPuddleNormalStage)
#endif
#endif
#endif
// [0] x roughness, y metal (the material's, without a map), z 1 = the rma map is bound (s_fxMaterial: R roughness,
//     G metal, B occlusion), 2 = the normal map in its place (B roughness, A metal; the albedo's alpha is the
//     occlusion, the material opaque), w 1 = stage 1 is the baked light (FF_STAGE1_FACTOR)
// [1] x the exposure, y the emission's strength (0: no map), z 1 = a puddle mesh, w the normal map's y: 1 along the
//     texture's v, -1 against it
// [2] x 1 = an instanced draw: v_color1.a is its dither code (ff_instances.sh), y 1 = the second texture coordinates'
// u is the ambient's occlusion (EffectsSurfaceMaterial::vertex_occlusion), z 1 = two-sided: a back face is lit as the
// side the viewer sees, w = a tree's mip bias on its albedo (negative: finer)
// [3], [4] a tree (EffectsSurfaceMaterial::foliage; [4].w 1, else all 0): [3] x brightness, y saturation, z contrast
//     of the albedo, w the power of the ambient's occlusion; [4] x the roughness's scale over the normal map's 1 -
//     alpha, y the normal map's slope, z the sun through the leaves; the emission stage holds its subsurface map
//     Running water (FX_FF_RIVER): [3] x the seconds, y a plain strip's flow (0: the vertices carry it)
// [5] the albedo's coordinates (an atlas region, EffectsSurfaceMaterial::albedo_uv): uv * xy + zw; the other maps keep
//     the model's
// [6], [7] the sea's wetness on a shore material (render::EffectsShoreWetness; [7].z 1, else all 0): [6] x the water's
//     still level (world y), y the edge, z the darkening, w the wet roughness; [7] x 1 / (speed x drying), y the same
//     for the film's drying; [7].w 1 = a wet character (u_fxCharWet)
// [8] the shore's wetness history over the square at unit 8 (src/effects/shore_wetness.hpp), with [7].z: x, z of its
//     smallest corner (world), 1 / its side, w the height step between its channels (0: none, the resting state)
// [9], [10] a tree of the later look (EffectsFoliageLook::shade_ao_strength; [9].x < 0: none): [9] x the occlusion's
//     strength in the shade, y 1 = leaf normals are folded towards the viewer; [10] xyz the crown's one colour, w how
//     much of the leaves' own it replaces
uniform vec4 u_fxPbr[11];
// A character's wetness by Caribbean Legend's characters_wetness: [0..7] its wetness at 32 heights from its feet up,
// [8] x its feet's height (world y), y 1 / its height, z the darkening, w the wet roughness
uniform vec4 u_fxCharWet[9];

#ifdef FF_PLAIN
// Caribbean Legend's foliage colour adjustment: saturation about the luminance, contrast about 0.18, brightness.
vec3 ffFoliageAlbedo(vec3 color)
{
    float luminance = dot(color, vec3(0.2126, 0.7152, 0.0722));
    color = max(mix(vec3_splat(luminance), color, u_fxPbr[3].y), vec3_splat(0.0));
    return clamp(0.18 * pow(color / 0.18, vec3_splat(u_fxPbr[3].z)) * u_fxPbr[3].x, 0.0, 1.0);
}

// Leaves of one crown colour, keeping their own luminance.
vec3 ffFoliageCrown(vec3 color)
{
    return mix(color, u_fxPbr[10].rgb * (fxLuma(color) / 0.18), u_fxPbr[10].w);
}

// The later look's occlusion: up to strength 1 a share of the map's, above it the map's deepened where it is dark.
float ffFoliageOcclusion(float occlusion, float strength)
{
    float v = clamp(occlusion, 0.001, 1.0);
    return strength <= 1.0 ? mix(1.0, v, strength) : mix(v, pow(v, strength), smoothstep(0.15, 0.55, 1.0 - v));
}
#endif

void main()
{
    vec3 P = v_position.xyz;
    vec3 V = normalize(-P);
    vec3 Ng = normalize(v_normal.xyz);
    if (u_fxPbr[2].z > 0.5)
    {
        // The facing from the triangle itself, so the row order of the target does not matter.
        vec3 face = cross(dFdx(P), dFdy(P));
        if (dot(face, V) < 0.0) face = -face;
        if (dot(Ng, face) < 0.0) Ng = -Ng;
    }
#ifdef FX_FF_LAYER
    vec2 frameUv = v_texcoord0.xy;
    vec2 uv = frameUv * u_fxLayer[0].x;
    vec3 uvR = vec3(frameUv * u_fxLayer[0].y, 0.0);
    vec3 uvG = vec3(frameUv * u_fxLayer[0].z, 1.0);
    vec3 uvB = vec3(frameUv * u_fxLayer[0].w, 2.0);
    vec3 weight = texture2D(s_fxLayerMask, v_texcoord1.xy).rgb;
    // Blended as light, each layer decoded first (that game samples its colour maps through sRGB views). Opaque: the
    // vertices of its sea floors carry alphas that fall to 0 under the water, and its layered surfaces do not read them.
    vec4 albedo = vec4(ffLayerBlend(vec4(fxSrgbDecode(texture2D(s_tex0, uv * u_fxPbr[5].xy + u_fxPbr[5].zw).rgb), 0.0),
                                    ffLayerShares(weight * u_fxLayer[1].xyz),
                                    vec4(fxSrgbDecode(texture2DArray(s_fxLayerAlbedo, uvR).rgb), 0.0),
                                    vec4(fxSrgbDecode(texture2DArray(s_fxLayerAlbedo, uvG).rgb), 0.0),
                                    vec4(fxSrgbDecode(texture2DArray(s_fxLayerAlbedo, uvB).rgb), 0.0)).rgb,
                       1.0);
#elif defined(FX_FF_PAINT)
    vec3 paintedP = mul(u_fxLampView, vec4(P, 1.0)).xyz;
    FfPaintedPoint paintedAt =
        ffPaintedPoint(v_texcoord0.xy, paintedP, normalize(mul(u_fxLampView, vec4(Ng, 0.0)).xyz));
    paintedAt.N = Ng;
#ifdef FX_LIGHT_NORMALMAP
    fxReliefFrame(Ng, P, vec2(1.0, 0.0), vec2(0.0, 1.0), paintedAt.gx, paintedAt.gy);
#endif
    FfPainted painted =
        ffPainted(paintedAt, v_texcoord2.xyz, v_texcoord3, v_texcoord4, dFdx(v_texcoord4), dFdy(v_texcoord4),
                  vec2(v_texcoord2.w * 0.5, v_matDiffuse.x), v_matDiffuse.yz);
    vec4 albedo = vec4(painted.colour, 1.0);
#else
    vec2 frameUv = v_texcoord0.xy;
    vec2 uv = frameUv;
    // A biased lookup costs the driver's anisotropy on the ground and walls (seen on the host GPU): only a tree takes it.
    vec2 albedoUv = uv * u_fxPbr[5].xy + u_fxPbr[5].zw;
    vec4 albedo;
    if (u_fxPbr[2].w != 0.0)
        albedo = texture2DBias(s_tex0, albedoUv, u_fxPbr[2].w);
    else
        albedo = texture2D(s_tex0, albedoUv);
    float packedOcclusion = albedo.a;
    if (u_fxPbr[0].z > 1.5)
        albedo.a = 1.0;
    albedo.a *= v_color0.a;
    vec4 stage1 = vec4_splat(1.0);
    if (u_fxPbr[0].w > 0.5)
    {
        stage1 = texture2D(s_tex1, v_texcoord1.xy);
        albedo.a = min(albedo.a * stage1.a * FF_STAGE1_FACTOR, 1.0); // theirs multiplies all four channels
    }
#endif
    // An instance between two levels of detail: the pixels of one level, by screen-space noise; the alpha test or the
    // coverage drops the others.
    if (u_fxPbr[2].x > 0.5)
    {
        float code = v_color1.a;
        float noise = fxNoise(gl_FragCoord.xy);
        if (code < 1.5 ? noise >= code : noise < code - 2.0)
            albedo.a = 0.0;
    }
#ifndef FF_PLAIN
    vec3 base = albedo.rgb; // already light
#else
    vec3 base = fxSrgbDecode(albedo.rgb);
#endif
#ifdef FX_FF_TERRAIN
    // The ground's colour where the object meets it, keeping the object's own luminance by preserve_luminance.
    vec3 groundColour;
    float groundRoughness;
    float groundOcclusion;
    float groundShare = ffTerrainBlend(mul(u_fxLampView, vec4(P, 1.0)).xyz, normalize(mul(u_fxLampView, vec4(Ng, 0.0)).xyz),
                                       groundColour, groundRoughness, groundOcclusion);
    float detail = mix(1.0, clamp(fxLuma(base) / 0.18, 0.25, 2.0), clamp(u_fxTerrain[2].x, 0.0, 1.0));
    base = mix(base, clamp(groundColour * detail, 0.0, 1.0), groundShare);
#endif
#ifdef FX_FF_LAYER
    if (u_fxPbr[0].w > 0.5)
        base *= fxSrgbDecode(texture2D(s_fxLayerStage1, v_texcoord1.xy).rgb) * FF_STAGE1_FACTOR;
#elif defined(FX_FF_PAINT)
    if (u_fxPbr[0].w > 0.5)
        base *= fxSrgbDecode(texture2D(s_tex1, v_texcoord1.xy).rgb) * FF_STAGE1_FACTOR;
#else
    if (u_fxPbr[0].w > 0.5)
        base *= fxSrgbDecode(stage1.rgb) * FF_STAGE1_FACTOR;
#endif
#ifdef FF_PLAIN
    bool foliage = u_fxPbr[4].w > 0.5;
    bool leaf = false; // of the later look
    vec4 subsurface = vec4(0.0, 0.0, 0.0, 1.0);
    if (foliage)
    {
        subsurface = texture2D(s_fxEmission, uv);
        subsurface.rgb = fxSrgbDecode(subsurface.rgb);
        base = ffFoliageAlbedo(base);
        // Bark lets no light through: its subsurface colour is black.
        leaf = u_fxPbr[9].x >= 0.0 && max(max(subsurface.r, subsurface.g), subsurface.b) > 0.0005;
        if (leaf)
        {
            base = clamp(ffFoliageCrown(base), 0.0, 1.0);
            subsurface.rgb = ffFoliageCrown(subsurface.rgb);
        }
    }
#endif

#ifdef FX_FF_PAINT
    vec3 N = painted.N;
    float roughness = painted.roughness;
    float metal = 0.0;
    float occlusion = painted.occlusion;
#else
    vec3 N = Ng;
#ifdef FX_LIGHT_NORMALMAP
    vec3 gu;
    vec3 gv;
    fxReliefFrame(Ng, P, dFdx(frameUv), dFdy(frameUv), gu, gv);
#ifdef FX_FF_LAYER
    vec2 relief = ffLayerBlend(texture2D(s_fxNormalMap, uv), ffLayerShares(weight * u_fxLayer[3].xyz),
                               texture2DArray(s_fxLayerNormal, uvR), texture2DArray(s_fxLayerNormal, uvG),
                               texture2DArray(s_fxLayerNormal, uvB)).rg;
#else
    vec2 relief = texture2D(s_fxNormalMap, uv).rg;
#endif
    if (u_fxPbr[1].w < 0.0)
        relief.y = 1.0 - relief.y;
#ifdef FF_PLAIN
    if (foliage)
        relief = 0.5 + (relief - 0.5) * u_fxPbr[4].y;
#endif
    N = fxPerturbNormal(Ng, gu, gv, relief);
#endif
#ifdef FF_PLAIN
    if (leaf && u_fxPbr[9].y > 0.5)
        N = normalize(N + V * (2.0 * max(-dot(N, V), 0.0)));
#endif
    float roughness = u_fxPbr[0].x;
#if defined(FX_LIGHT_NORMALMAP) && defined(FF_PLAIN)
    if (foliage)
        roughness = clamp((1.0 - texture2D(s_fxNormalMap, uv).a) * u_fxPbr[4].x, 0.08, 1.0);
#endif
    float metal = u_fxPbr[0].y;
    float occlusion = 1.0;
    if (u_fxPbr[0].z > 0.5)
    {
#ifdef FX_FF_LAYER
        vec4 rma = ffLayerBlend(texture2D(s_fxMaterial, uv), ffLayerShares(weight * u_fxLayer[2].xyz),
                                texture2DArray(s_fxLayerMaterial, uvR), texture2DArray(s_fxLayerMaterial, uvG),
                                texture2DArray(s_fxLayerMaterial, uvB));
#else
        vec4 rma = texture2D(s_fxMaterial, uv);
#endif
#ifdef FF_PLAIN
        // One read whichever map is bound, its channels chosen by weight: a branch here becomes a select of texels.
        rma.rgb = mix(rma.rgb, vec3(rma.b, rma.a, packedOcclusion), step(1.5, u_fxPbr[0].z));
#endif
        roughness = rma.r;
        metal = rma.g;
        occlusion = rma.b;
    }
    if (u_fxPbr[2].y > 0.5)
        occlusion *= v_texcoord1.x;
#endif
#ifdef FX_FF_TERRAIN
    // The ground's roughness and occlusion, no metal (their blend of the rma maps); its normal maps are not in the
    // clip: the object's own relief fades towards its surface.
    roughness = mix(roughness, groundRoughness, groundShare);
    metal *= 1.0 - groundShare;
    occlusion = mix(occlusion, groundOcclusion, groundShare);
    N = normalize(mix(N, Ng, groundShare));
#endif
#ifdef FX_FF_RIVER
    bool plainStrip = u_fxPbr[3].y != 0.0;
    RiverStrip strip = ffRiverStrip(plainStrip ? vec2(-4101.0, u_fxPbr[3].y) : v_texcoord1.xy);
    vec3 paint = plainStrip ? FF_RIVER_PLAIN : clamp(v_matDiffuse.rgb, 0.0, 1.0);
    vec2 dux = dFdx(frameUv);
    vec2 duy = dFdy(frameUv);
    RiverLook river = ffRiverLook(strip, frameUv, abs(dux) + abs(duy), paint,
                                  mul(u_fxLampView, vec4(Ng, 0.0)).y, u_fxPbr[3].x);
    vec3 across;
    vec3 along;
    fxReliefFrame(Ng, P, dux, duy, across, along);
    N = normalize(Ng - river.slope.x * across / max(length(across), 1e-6) -
                  river.slope.y * along / max(length(along), 1e-6));
    // Clear water is dark: little of the light it takes comes back out. A game's colour for it is that light's.
    base = mix(mix(vec3(0.012, 0.028, 0.024), 0.18 * strip.tint, strip.tinted), vec3(0.62, 0.65, 0.64), river.foam);
    roughness = mix(0.075 + 0.24 * river.fall, 0.8, river.foam);
    float glancing = pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 5.0);
    albedo.a = river.cover * mix(paint.b, 1.0, max(glancing, river.foam));
#endif
#ifdef FF_PLAIN
    // A tree's own occlusion: the subsurface map's alpha (times the mesh's) to the look's power.
    float leafShade = 1.0; // a leaf's occlusion out of the sun; `occlusion` is then its in the sun
    if (foliage)
    {
        leafShade = ffFoliageOcclusion(subsurface.a * occlusion, u_fxPbr[9].x);
        occlusion = u_fxPbr[9].x < 0.0 ? pow(max(subsurface.a * occlusion, 0.001), u_fxPbr[3].w)
                                       : ffFoliageOcclusion(subsurface.a * occlusion, u_fxPbr[3].w);
    }
#endif
    // GGX stays finite; the highlight fades out towards full roughness, as the materials were authored (a map's
    // roughness 1 is a matte surface without one).
    vec3 Pw = mul(u_fxLampView, vec4(P, 1.0)).xyz;
    vec3 Nw = normalize(mul(u_fxLampView, vec4(Ng, 0.0)).xyz);
    vec2 skySeen = ffVisibility(P, Ng);
    if (u_fxPbr[7].z > 0.5)
    {
        // Caribbean Legend's shore wetness where its history has settled: the wetness rises with the water's contact
        // (soft over the edge) and dries otherwise, so it rests at 1 - (1 - contact) / (speed x drying x contact);
        // under the still water it is 1. Wet darkens the albedo and lowers the roughness (apply_shore_wetness).
        float contact = smoothstep(-u_fxPbr[6].y, u_fxPbr[6].y, u_fxPbr[6].x - Pw.y);
        vec2 wet = contact > 0.0 ? clamp(1.0 - (1.0 - contact) * u_fxPbr[7].xy / contact, 0.0, 1.0)
                                 : vec2_splat(0.0);
#ifndef FX_FF_INTERIOR
        // Where the history covers the pixel: its wetness at the pixel's height, between the two nearest of its 16
        // heights (4 a layer; the darkening's layers 0-3, the film's 4-7). Above the top one none:
        // no wave reaches above a column's top.
        vec2 at = (Pw.xz - u_fxPbr[8].xy) * u_fxPbr[8].z;
        if (u_fxPbr[8].w > 0.0 && all(greaterThanEqual(at, vec2_splat(0.0))) && all(lessThan(at, vec2_splat(1.0))))
        {
            float above = (Pw.y - u_fxPbr[6].x) / u_fxPbr[8].w;
            if (above > 15.0 + 0.01 / u_fxPbr[8].w)
                wet = vec2_splat(0.0);
            else
            {
                float level = clamp(above, 0.0, 15.0);
                float low = min(floor(level), 14.0);
                vec2 layers = floor(vec2(low, low + 1.0) * 0.25);
                vec4 channels = vec4(0.0, 1.0, 2.0, 3.0);
                vec4 pickLow = vec4(equal(channels, vec4_splat(low - 4.0 * layers.x))) * (low + 1.0 - level);
                vec4 pickHigh = vec4(equal(channels, vec4_splat(low + 1.0 - 4.0 * layers.y))) * (level - low);
                wet = vec2(dot(ffShoreHistory(at, layers.x), pickLow) + dot(ffShoreHistory(at, layers.y), pickHigh),
                           dot(ffShoreHistory(at, 4.0 + layers.x), pickLow) +
                               dot(ffShoreHistory(at, 4.0 + layers.y), pickHigh));
            }
        }
#endif
        // Under the water no film of air over water mirrors the sky, and the water itself takes most of what the pores
        // darken: both fade out over the first 35 cm of still depth, as the game does on its sunken sand.
        float sunken = smoothstep(0.0, 0.35, u_fxPbr[6].x - Pw.y);
        wet *= vec2(1.0 - 0.68 * sunken, 1.0 - sunken);
        base *= exp2(-2.0 * u_fxPbr[6].z * wet.x);
        roughness = mix(roughness, min(roughness, clamp(u_fxPbr[6].w, 0.045, 1.0)), max(wet.y, wet.x * 0.2));
    }
    if (u_fxPbr[7].w > 0.5)
    {
        // The wetness at this pixel's height on the character, between its two nearest heights (their
        // apply_character_wetness): it darkens the albedo and lowers the roughness.
        float at = clamp((Pw.y - u_fxCharWet[8].x) * u_fxCharWet[8].y, 0.0, 1.0) * 31.0;
        int low = int(at);
        int high = min(low + 1, 31);
        float a = u_fxCharWet[low / 4][low - (low / 4) * 4];
        float b = u_fxCharWet[high / 4][high - (high / 4) * 4];
        float wet = mix(a, b, smoothstep(0.0, 1.0, fract(at)));
        base *= exp2(-u_fxCharWet[8].z * wet * 2.0);
        roughness = mix(roughness, min(roughness, clamp(u_fxCharWet[8].w, 0.045, 1.0)), wet);
    }
#ifdef FX_FF_WET
    float wetHere = ffWetAt(Nw.y, skySeen.y);
    // Caribbean Legend's weather roughness where the rain reaches: (2 - wetness) / 2, halved when soaked.
    roughness *= 1.0 - 0.5 * wetHere;
#ifdef FF_PLAIN
    if (u_fxPbr[1].z > 0.5)
    {
        // A game's puddle mesh over its ground (ff_puddle.sh), transparent when dry: its mask (through the game's
        // curve, a square root) is the bed; its normal map drifting at two scales is the water's surface, the rain's
        // rings stir it.
        vec2 puddle = ffPuddle(sqrt(texture2D(s_fxPuddleMask, uv).r), wetHere);
        float t = u_fxWet[1].w;
        vec2 slope = (texture2D(s_fxPuddleNormal, v_texcoord1.xy * 5.5 + t * vec2(0.03, 0.019)).rg +
                      texture2D(s_fxPuddleNormal, v_texcoord1.xy * 9.35 - t * vec2(0.018, 0.0114)).rg - 1.0) * 0.2;
        // Blended (GEOM's surface), so no discard here: the opaque twins keep early depth.
        vec4 cover = ffPuddleCover(puddle);
        base = cover.rgb;
        albedo.a = cover.a;
        slope += ffPuddleRipples(Pw.xz, u_fxWet[0].z, t);
        vec3 water = normalize(Ng + mul(vec4(-slope.x, 0.0, -slope.y, 0.0), u_fxLampView).xyz);
        N = normalize(mix(N, water, puddle.x));
        roughness = mix(roughness, FF_PUDDLE_ROUGHNESS, puddle.x);
        metal *= 1.0 - puddle.x;
    }
#endif
#endif
    roughness = clamp(roughness, 0.045, 1.0);
    vec2 spec = vec2(roughness, 1.0 - roughness);
#ifdef FF_PLAIN
    if (leaf)
        spec.y = smoothstep(0.0, 0.4, spec.y);
#endif

    float sunReach = ffSunReach(skySeen.y);
    vec3 pointDiffuse;
    vec3 pointSpecular;
    fxPointTerms(Ng, N, P, V, spec, pointDiffuse, pointSpecular);
#ifdef FX_FF_LAMPS
    vec3 lampMoved;
    vec3 lampSpecular;
    vec4 lamps = ffLampLight(Pw, Nw, normalize(mul(u_fxLampView, vec4(N, 0.0)).xyz),
                             normalize(mul(u_fxLampView, vec4(V, 0.0)).xyz), spec, lampMoved, lampSpecular);
#else
    vec3 lampMoved = vec3_splat(0.0);
    vec3 lampSpecular = vec3_splat(0.0);
    vec4 lamps = vec4_splat(0.0);
#endif
    float aoVolume = 1.0;
    float contact = 1.0;
#ifdef FX_FF_AO
    vec4 aoLobes = ffAoLobes(Nw);
    float aoLobeSum = max(dot(aoLobes, vec4_splat(1.0)), 1e-4);
    if (u_fxAoParams.x > 0.0)
        aoVolume = ffAoVolume(P, Ng, aoLobes, aoLobeSum);
    contact = ffContact(P, Ng, aoLobes, aoLobeSum);
#endif
    vec3 L = u_fxLight[0].xyz;
    float sunShadow = 0.0;
#ifdef FF_PLAIN
    float sunHere = sunReach > 0.0 && (foliage || dot(N, L) > 0.0) ? fxSunShadow(P, Ng) * sunReach : 0.0;
    if (dot(N, L) > 0.0)
        sunShadow = sunHere;
    float leafOcclusion = occlusion;
    if (leaf)
        occlusion = mix(leafShade, occlusion, smoothstep(0.15, 0.85, sunHere));
#else
    if (sunReach > 0.0 && dot(N, L) > 0.0)
        sunShadow = fxSunShadow(P, Ng) * sunReach;
#endif
    vec3 sun = fxLightColor(u_fxLight[1].rgb);
    // The material's own occlusion shades its direct light too, down to a tenth, or a tree's leaves only in a game
    // whose occlusion is the ambient's (u_fxLight[7].w); the AO volume, a place's, only the ambient; the things standing
    // against the surface, which its own map cannot know, every light of it.
    float directShade = mix(0.1, 1.0, clamp(occlusion, 0.0, 1.0));
#ifdef FF_PLAIN
    if (!foliage)
#endif
        directShade = mix(directShade, 1.0, u_fxLight[7].w);
    directShade *= contact;
    vec3 direct = (sun * (max(dot(N, L), 0.0) * sunShadow) + pointDiffuse + lamps.rgb + lampMoved) * directShade;
#ifdef FF_PLAIN
    vec3 through = vec3_splat(0.0);
    if (foliage)
    {
        // The sun through the leaves from behind, strongest looking into it (Caribbean Legend's foliage transmission;
        // its 1 / pi is in our sun's scale).
        float facing = u_fxPbr[9].x < 0.0 ? step(0.0, dot(N, V)) : smoothstep(-0.2, 0.2, dot(N, V));
        float back = mix(max(dot(N, L), 0.0), max(dot(-N, L), 0.0), facing);
        float forward = pow(max(dot(-L, V), 0.0), 4.0);
        through = sun * subsurface.rgb * (u_fxPbr[3].x * u_fxPbr[4].z * back * (0.15 + 0.35 * forward) * leafOcclusion *
                                          sunHere * directShade);
    }
#endif
    float ambientShade = occlusion * aoVolume * contact;
    vec3 ambient = fxAmbient(N);
#ifdef FX_FF_INTERIOR
    vec3 interiorN = normalize(mul(u_fxLampView, vec4(N, 0.0)).xyz);
    vec3 interiorR = normalize(mul(u_fxLampView, vec4(reflect(-V, N), 0.0)).xyz);
    vec4 interiorVolumes;
    vec4 interiorResponse;
    float interiorCover;
    vec3 windowTint;
    ffInteriorVolumes(Pw, interiorVolumes, interiorResponse, interiorCover, windowTint);
    vec3 bakedN;
    vec3 bakedR;
    ffInteriorProbes(Pw, Nw, interiorN, interiorR, interiorVolumes, bakedN, bakedR);
    ambient = ffInteriorAmbient(ambient, interiorResponse, interiorCover, bakedN) +
              ffInteriorWindows(Pw, interiorN, interiorVolumes, windowTint);
#endif
    ambient *= ambientShade;
    vec3 color = base * (1.0 - metal) * (direct + ambient);
#ifdef FF_PLAIN
    color += through;
#endif
#ifdef FX_FF_CAUSTICS
    // What the water over a place's floor makes of the sun's and the ambient's light.
    if (u_fxCaustics[1].w > 0.0)
    {
        vec3 underSun, underSky;
        ffBedLight(Pw, Nw, mul(u_fxLampView, vec4(L, 0.0)).xyz, mul(u_fxLampView, vec4(0.0, 0.0, 0.0, 1.0)).xyz,
                   underSun, underSky);
        color += base * (1.0 - metal) * (sun * (max(dot(N, L), 0.0) * sunShadow) * (underSun - vec3_splat(1.0)) +
                                         ambient * (underSky - vec3_splat(1.0)));
    }
#endif
    // Schlick's Fresnel at N.V for every light, F0 0.04 for dielectrics and the albedo for metals.
    vec3 F0 = mix(vec3_splat(0.04), base, metal);
    float nv = max(dot(N, V), 1e-4);
    vec3 fresnel = F0 + (vec3_splat(1.0) - F0) * pow(1.0 - nv, 5.0);
    color += fresnel * (fxSunSpecular(N, V, spec) * sunShadow + pointSpecular + lampSpecular) * directShade;
    // The ambient's reflection: the hemisphere along the reflected ray through the split sum's analytic fit.
    vec3 R = reflect(-V, N);
    vec3 reflected = fxReflectedAmbient(R);
#ifdef FX_FF_INTERIOR
    // Indoors that game reflects its local probes, the lit room; here the room's light along the reflected ray.
    reflected = ffInteriorAmbient(reflected, interiorResponse, interiorCover, bakedR);
#endif
    color += fxEnvSpecular(F0, roughness, nv) * reflected * (ambientShade * spec.y);
#ifdef FF_PLAIN
    if (u_fxPbr[1].y > 0.0)
    {
        vec3 emission = texture2D(s_fxEmission, uv).rgb;
        color += emission * emission * u_fxPbr[1].y;
    }
#endif
    color = fxSceneCompress(color * u_fxPbr[1].x);
    gl_FragColor = ffFinish(vec4(sqrt(clamp(color, 0.0, 1.0)), albedo.a));
    FF_SLOPE_DEPTH();
}
