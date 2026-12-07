// The sea's surface in its vertex port (vs_port_sea2), the coast foam's (vs_port_coastfoam) and the sea's self-check
// (vs_sea_check.sc): the wave field's displacement of a point of the still water and the displaced surface's normal,
// from the samples the CPU made (src/libs/sea/src/ocean_field.cpp, Field::Point: the same bilinear sample and
// derivatives) and the registers of src/libs/sea/include/sea_surface_gpu.hpp.
// c8.w = 0: the CPU displaced the sea's vertices itself (until the self-check passed); they are used as given.
#ifndef SEA_SURFACE_SH
#define SEA_SURFACE_SH

#include "sea_noise.sh"

// The field: the cascades' samples stacked in one RGBA16F texture (dx, h, dz, whitecap foam per texel), read texel by texel at the
// vertex texture unit, as the skinned draws read their bone palettes (ff_skin.sh). D3DVERTEXTEXTURESAMPLER0.
SAMPLER2D(s_vtex, 13);

// The bilinear sample of the cascade in rows `row` .. at the sample coordinate `t`: its displacement, its change per
// sample along t.x and t.y, and its whitecaps' foam.
void seaBilinear(vec2 t, float row, out vec3 value, out vec3 alongU, out vec3 alongV, out float foam)
{
    float size = float(textureSize(s_vtex, 0).x);
    vec2 i = floor(t);
    vec2 f = t - i;
    vec2 w0 = mod(i, size);
    vec2 w1 = mod(i + 1.0, size);
    ivec2 i0 = ivec2(w0.x, w0.y + row);
    ivec2 i1 = ivec2(w1.x, w1.y + row);
    vec4 b1 = texelFetch(s_vtex, i0, 0);
    vec4 b2 = texelFetch(s_vtex, ivec2(i1.x, i0.y), 0);
    vec4 b3 = texelFetch(s_vtex, ivec2(i0.x, i1.y), 0);
    vec4 b4 = texelFetch(s_vtex, i1, 0);
    value = mix(mix(b1.xyz, b2.xyz, f.x), mix(b3.xyz, b4.xyz, f.x), f.y);
    alongU = mix(b2.xyz - b1.xyz, b4.xyz - b3.xyz, f.y);
    alongV = mix(b3.xyz - b1.xyz, b4.xyz - b2.xyz, f.x);
    foam = mix(mix(b1.w, b2.w, f.x), mix(b3.w, b4.w, f.x), f.y);
}

// The cascade of register `cascade` (sea_gpu::cascade_register) at the still point `local`: adds its displacement,
// that displacement's derivatives per metre along x and z, and its foam (the main cascade's whitecaps, the coarsest's
// crest foam).
void seaCascade(vec2 local, vec4 cascade, inout vec3 offset, inout vec3 alongX, inout vec3 alongZ, inout float foam)
{
    if (cascade.w < 0.0)
        return;
    vec3 value, alongU, alongV;
    float cascadeFoam;
    seaBilinear(local * cascade.x + cascade.yz, cascade.w, value, alongU, alongV, cascadeFoam);
    offset += value;
    alongX += alongU * cascade.x;
    alongZ += alongV * cascade.x;
    foam += cascadeFoam;
}

// The main cascade's second sample (sea_gpu's constants): cos and sin of 28 degrees times 0.83, the weights.
#define SEA_SECONDARY_SCALE 0.83
#define SEA_SECONDARY_C 0.73284836 // cos(28 degrees) * 0.83
#define SEA_SECONDARY_S 0.38966059 // sin(28 degrees) * 0.83
#define SEA_PRIMARY_WEIGHT 0.77395730   // 0.55 / |(0.55, 0.45)|
#define SEA_SECONDARY_WEIGHT 0.63323779 // 0.45 / |(0.55, 0.45)|
#define SEA_SECONDARY_MIX 0.45

// The warp noise's value at an integer cell, in [-1, 1] (sea_gpu::warp_hash: the same integer hash).
vec2 seaWarpHash(vec2 cell)
{
    return vec2(seaCellBits(cell)) * (2.0 / 16777215.0) - vec2_splat(1.0);
}

// The main cascade's two sample coordinates at the still point `local` (sea_gpu::main_sampling_registers in `c9`,
// `c10`; Field::SampleMain): pushed by the warp, and that rotated and scaled; `coordinates` both divided by the size
// (the pixel shader's slopes and foam), `warp` the push's derivatives (along x: xy, along z: zw).
void seaMainCoordinates(vec2 local, vec4 cascade, vec4 c9, vec4 c10, out vec2 t, out vec2 t2, out vec4 coordinates,
                        out vec4 warp)
{
    vec2 q = local * c9.y + c10.zw;
    vec2 cq = floor(q);
    vec2 l = q - cq;
    vec2 cell = c10.xy + cq;
    vec2 blend = l * l * l * (l * (l * 6.0 - 15.0) + 10.0);
    vec2 slope = 30.0 * l * l * (l - 1.0) * (l - 1.0) * c9.x * c9.y;
    vec2 n00 = seaWarpHash(cell);
    vec2 n10 = seaWarpHash(cell + vec2(1.0, 0.0));
    vec2 n01 = seaWarpHash(cell + vec2(0.0, 1.0));
    vec2 n11 = seaWarpHash(cell + vec2(1.0, 1.0));
    vec2 low = mix(n00, n10, blend.x);
    vec2 high = mix(n01, n11, blend.x);
    vec2 push = mix(low, high, blend.y) * c9.x;
    warp = vec4(mix(n10 - n00, n11 - n01, blend.y) * slope.x, (high - low) * slope.y);
    t = (local + push) * cascade.x;
    t2 = vec2(SEA_SECONDARY_C * t.x - SEA_SECONDARY_S * t.y, SEA_SECONDARY_S * t.x + SEA_SECONDARY_C * t.y) + c9.zw;
    t += cascade.yz;
    coordinates = vec4(t, t2) / float(textureSize(s_vtex, 0).x);
}

// The main cascade sampled at both coordinates, the second's displacement turned back, weighted; adds as seaCascade.
void seaMainCascade(vec2 local, vec4 cascade, vec4 c9, vec4 c10, inout vec3 offset, inout vec3 alongX,
                    inout vec3 alongZ, inout float foam, out vec4 coordinates, out vec4 warp)
{
    vec2 t, t2;
    seaMainCoordinates(local, cascade, c9, c10, t, t2, coordinates, warp);
    vec3 a, aU, aV, b, bU, bV;
    float fa, fb;
    seaBilinear(t, cascade.w, a, aU, aV, fa);
    seaBilinear(t2, cascade.w, b, bU, bV, fb);
    vec3 b1U = bU * SEA_SECONDARY_C + bV * SEA_SECONDARY_S;
    vec3 b1V = bV * SEA_SECONDARY_C - bU * SEA_SECONDARY_S;
    // Turned back: R transposed on x and z (the unscaled rotation).
    float c = SEA_SECONDARY_C / SEA_SECONDARY_SCALE, s = SEA_SECONDARY_S / SEA_SECONDARY_SCALE;
    b = vec3(c * b.x + s * b.z, b.y, c * b.z - s * b.x);
    b1U = vec3(c * b1U.x + s * b1U.z, b1U.y, c * b1U.z - s * b1U.x);
    b1V = vec3(c * b1V.x + s * b1V.z, b1V.y, c * b1V.z - s * b1V.x);
    vec3 alongU = (aU * SEA_PRIMARY_WEIGHT + b1U * SEA_SECONDARY_WEIGHT) * cascade.x;
    vec3 alongV = (aV * SEA_PRIMARY_WEIGHT + b1V * SEA_SECONDARY_WEIGHT) * cascade.x;
    offset += a * SEA_PRIMARY_WEIGHT + b * SEA_SECONDARY_WEIGHT;
    alongX += alongU * (1.0 + warp.x) + alongV * warp.y;
    alongZ += alongU * warp.z + alongV * (1.0 + warp.w);
    foam += mix(fa, fb, SEA_SECONDARY_MIX);
}

// The main cascade's coordinates for the pixel shader without sampling (beyond the sea's reach, or where the CPU
// displaced the vertices): as seaMainCoordinates, or the plain sample coordinate when it is sampled as the others.
void seaMainPixelCoordinates(vec2 local, int first, out vec4 coordinates, out vec4 warp)
{
    vec4 cascade = u_vsc[first + 1];
    coordinates = vec4((local * cascade.x + cascade.yz) / float(textureSize(s_vtex, 0).x), 0.0, 0.0);
    warp = vec4_splat(0.0);
    if (u_vsc[first + 5].y > 0.0 && cascade.w >= 0.0)
    {
        vec2 t, t2;
        seaMainCoordinates(local, cascade, u_vsc[first + 5], u_vsc[first + 6], t, t2, coordinates, warp);
    }
}

#ifdef SEA_SHORE
// The place's shore (the sea port only; src/libs/sea/src/ocean_shore.hpp, Shore::Apply: the same texels and formulas;
// registers c11..c17 of sea_surface_gpu.hpp). RGBA32F at D3DVERTEXTEXTURESAMPLER1, 512 texels wide: rows 0.. the surf
// bands' premultiplied planes, 512.. the calm strips, 1024.. the distance to land, then the sea floor.
SAMPLER2D(s_vtex1, 15);
#define SEA_SHORE_GRID 512.0
#define SEA_TWO_PI 6.28318530718

// What the pixel shader takes from the shore at a vertex (`shore` below): x the share of the FFT slopes, y the calm
// strips' weight (the whitecaps'), zw the breaking waves' slope; (1, 1, 0, 0) without a shore.
#define SEA_SHORE_PARAM , inout vec4 shore
#define SEA_SHORE_ARG , shore

// Texel coordinate t of a block, bilinear between the four nearest, edges clamped (Shore::Texel).
vec4 seaShoreTexel(float block, vec2 t)
{
    t = clamp(t, vec2_splat(0.0), vec2_splat(SEA_SHORE_GRID - 1.0));
    vec2 i0 = floor(t);
    vec2 f = t - i0;
    vec2 i1 = min(i0 + 1.0, vec2_splat(SEA_SHORE_GRID - 1.0));
    float row = block * SEA_SHORE_GRID;
    vec4 a = texelFetch(s_vtex1, ivec2(i0.x, i0.y + row), 0);
    vec4 b = texelFetch(s_vtex1, ivec2(i1.x, i0.y + row), 0);
    vec4 c = texelFetch(s_vtex1, ivec2(i0.x, i1.y + row), 0);
    vec4 d = texelFetch(s_vtex1, ivec2(i1.x, i1.y + row), 0);
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

// The band grid's texel `offset` metres from its centre, 0 outside it (Shore::Grid).
vec4 seaShoreGrid(float block, vec2 offset)
{
    vec2 uv = offset / u_vsc[11].z + 0.5;
    if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0)
        return vec4_splat(0.0);
    return seaShoreTexel(block, uv * SEA_SHORE_GRID - 0.5);
}

// The macro cascade's share near the island (Shore::IslandWeight).
float seaIslandWeight(vec2 local)
{
    if (u_vsc[15].z <= 0.0)
        return 1.0;
    vec2 t = (local - u_vsc[15].xy) / u_vsc[15].z - 0.5;
    if (t.x < -0.5 || t.y < -0.5 || t.x > SEA_SHORE_GRID - 0.5 || t.y > SEA_SHORE_GRID - 0.5)
        return 1.0;
    float distance = seaShoreTexel(2.0, t).x;
    vec4 shape = u_vsc[16];
    if (distance >= shape.z)
        return 1.0;
    if (distance <= shape.y)
        return shape.x;
    float q = (distance - shape.y) / (shape.z - shape.y);
    float u = q / max(shape.w * (1.0 - q) + q, 1e-12);
    return shape.x + (1.0 - shape.x) * u * u * (3.0 - 2.0 * u);
}

// The water's depth over the place's sea floor at `local` (metres from the mesh's origin) for a surface at `level`: x
// the depth (metres), y how much of the floor's map is there (0..1), read before the colour
// curve (fs_port_sea2.sc seaFloorColour). Rows from block c17.w: the floor's height times its coverage, the coverage.
vec2 seaFloorDepth(vec2 local, float level)
{
    vec4 floorGrid = u_vsc[17];
    if (floorGrid.z <= 0.0)
        return vec2_splat(0.0);
    vec2 t = (local - floorGrid.xy) / floorGrid.z - 0.5;
    if (t.x < -0.5 || t.y < -0.5 || t.x > SEA_SHORE_GRID - 0.5 || t.y > SEA_SHORE_GRID - 0.5)
        return vec2_splat(0.0);
    vec2 s = seaShoreTexel(floorGrid.w, t).xy;
    if (s.y <= 0.0001)
        return vec2_splat(0.0);
    return vec2(max(level - s.x / s.y, 0.0), smoothstep(0.0, 1.0, s.y));
}

// The surf band at `offset` metres from the band grid's centre (Shore::Band): x metres seaward of the painted line, yz
// the shoreward slope of the band's fraction (1 / width per metre), w how much of the band is there.
vec4 seaSurfAt(vec2 offset)
{
    if (u_vsc[11].z <= 0.0)
        return vec4_splat(0.0);
    vec4 texel = seaShoreGrid(0.0, offset);
    if (texel.w <= 0.0001)
        return vec4_splat(0.0);
    vec2 slope = texel.yz / texel.w;
    float perMetre = length(slope);
    if (perMetre < 0.00001)
        return vec4_splat(0.0);
    float across = texel.x / texel.w - dot(offset, slope); // 0 on the line, 1 at the band's seaward edge
    float metres = across / perMetre;
    float toSea = u_vsc[11].w > 0.0 ? 1.0 - smoothstep(1.0 - u_vsc[11].w, 1.0, across) : step(across, 1.0);
    return vec4(metres, slope, texel.w * toSea * smoothstep(-1.5, 0.0, metres));
}

// The band's depth profile: 8 m at its seaward edge, 0 on the line.
float seaSurfDepth(vec4 band)
{
    return 8.0 * clamp(band.x * length(band.yz), 0.0, 1.0);
}

// The FFT waves' share over the band (Shore::FftWeight): c14.x on the line, 1 where the profile reaches c14.y.
float seaSurfFftShare(vec4 band)
{
    float shallow = mix(u_vsc[14].x, 1.0, smoothstep(0.0, max(u_vsc[14].y, 0.001), seaSurfDepth(band)));
    return mix(1.0, shallow, clamp(band.w, 0.0, 1.0));
}

// 0 inside a calm strip, 1 elsewhere (Shore::WaveWeight).
float seaShoreWaveWeightAt(vec2 offset)
{
    if (u_vsc[14].z <= 0.0)
        return 1.0;
    vec4 strip = seaShoreGrid(1.0, offset);
    if (strip.w <= 0.0001)
        return 1.0;
    // Metres into the strip from its seaward edge and from its landward one: still from 0.75 m in.
    vec2 inside = vec2(dot(offset, strip.xy) + strip.z, 0.0);
    inside.y = strip.w - inside.x;
    float still = smoothstep(0.0, 0.75, min(inside.x, inside.y));
    return 1.0 - still;
}

// The breakers' slow variation (ocean_shore.cpp kTrains): two trains of long crests fixed to the world, each drifting
// with the surf's clock, at the shore point `foot`. x the bend of the breakers' phase, y the lull of their height
// (1: full), zw the bend's change per metre for a point moving across `shoreward` (the shore point does not move along it).
#define SEA_TRAIN_A vec2(0.11324, 0.07638) // 2 pi / 46 m, heading 34 degrees
#define SEA_TRAIN_B vec2(-0.09498, 0.19473) // 2 pi / 29 m, heading 116 degrees
vec4 seaSurfVariation(vec2 foot, vec2 shoreward, float cycles)
{
    vec2 arg = vec2(dot(foot, SEA_TRAIN_A), dot(foot, SEA_TRAIN_B)) + u_vsc[13].zw + cycles * vec2(0.6, -0.75);
    vec2 wave = sin(arg);
    vec2 turn = cos(arg) * vec2(1.5, 1.0);
    vec2 gradient = turn.x * SEA_TRAIN_A + turn.y * SEA_TRAIN_B;
    float amount = u_vsc[13].y;
    return vec4(amount * dot(wave, vec2(1.5, 1.0)), mix(1.0, 0.65 + dot(wave, vec2(0.2, 0.15)), amount),
                amount * (gradient - shoreward * dot(shoreward, gradient)));
}

// The breaker's profile over one wave and its change with the phase (ocean_shore.cpp CrestShape): a first harmonic
// with a lagging second one, a second-order Stokes shape whose shoreward face is the steeper.
vec2 seaCrestShape(float phase)
{
    return vec2(sin(phase) + 0.2 * sin(2.0 * phase - 0.6), cos(phase) + 0.4 * cos(2.0 * phase - 0.6));
}

// What the pixel shader's surf foam reads at `local` (fs_port_sea2.sc seaSurfFoam): `band` x the band's profile depth
// (metres), y its coverage, zw the shoreward direction; `wave` x the breakers' phase without the clock's whole turns
// (the pixel shader adds them, 2 pi speed / spacing per second), y their lull, zw the point in metres from the surf
// map's centre (the foam patterns' place: steady while the mesh's origin moves). Zero outside a band.
void seaBreakerInputs(vec2 local, out vec4 band, out vec4 wave)
{
    band = vec4_splat(0.0);
    wave = vec4_splat(0.0);
    vec2 fromCentre = local - u_vsc[11].xy;
    vec4 surf = seaSurfAt(fromCentre);
    vec4 profile = u_vsc[12];
    if (surf.w <= 0.0001 || profile.x <= 0.0)
        return;
    vec2 shoreward = normalize(surf.yz);
    vec4 variation = seaSurfVariation(fromCentre + shoreward * surf.x, shoreward, u_vsc[13].x * profile.z / profile.y);
    band = vec4(seaSurfDepth(surf), surf.w, shoreward);
    wave = vec4(SEA_TWO_PI * surf.x / profile.y + variation.x, variation.y, fromCentre);
}

// The weights alone, where the vertex is not displaced here (beyond the reach, the CPU's vertices).
void seaShoreWeights(vec2 local, inout vec4 shore)
{
    vec2 offset = local - u_vsc[11].xy;
    shore.y = seaShoreWaveWeightAt(offset);
    shore.x = seaSurfFftShare(seaSurfAt(offset)) * shore.y;
}

// The FFT displacement at the still point `local` turned into the surface near the shore (Shore::Apply): the FFT
// share over the band, the breakers added (their slope into shore.zw), the calm strips stilled.
void seaSurfDisplace(vec2 local, inout vec3 offset, inout vec3 alongX, inout vec3 alongZ, inout vec4 shore)
{
    vec2 fromCentre = local - u_vsc[11].xy;
    vec4 surf = seaSurfAt(fromCentre);
    float share = seaSurfFftShare(surf);
    offset *= share;
    alongX *= share;
    alongZ *= share;
    vec4 profile = u_vsc[12]; // height, spacing, speed, steepness
    if (surf.w > 0.0001 && profile.x > 0.0)
    {
        vec2 shoreward = normalize(surf.yz);
        float cycles = u_vsc[13].x * profile.z / profile.y;
        vec4 variation = seaSurfVariation(fromCentre + shoreward * surf.x, shoreward, cycles);
        float k = SEA_TWO_PI / profile.y;
        vec2 crest = seaCrestShape(k * surf.x + SEA_TWO_PI * cycles + variation.x);
        float height = profile.x * surf.w * variation.y;
        float lean = max(profile.w, 1.0);
        float push = min(1.8 * height, u_vsc[14].w);
        float up = max(crest.x, 0.0);
        float rise = height * (pow(up, profile.w) + 0.3 * min(crest.x, 0.0));
        float forward = push * pow(up, lean);
        // Their change with the phase; the phase falls shoreward.
        vec2 perPhase = crest.x > 0.0 ? vec2(height * profile.w * pow(max(up, 1e-6), profile.w - 1.0),
                                             push * lean * pow(max(up, 1e-6), lean - 1.0))
                                      : vec2(0.3 * height, 0.0);
        perPhase *= crest.y;
        vec2 phaseSlope = variation.zw - shoreward * k;
        offset += vec3(shoreward.x * forward, rise, shoreward.y * forward);
        vec3 perStep = vec3(shoreward.x * perPhase.y, perPhase.x, shoreward.y * perPhase.y);
        alongX += perStep * phaseSlope.x;
        alongZ += perStep * phaseSlope.y;
        shore.zw = vec2(perStep.y * phaseSlope.x / max(1.0 + perStep.x * phaseSlope.x, 0.25),
                        perStep.y * phaseSlope.y / max(1.0 + perStep.z * phaseSlope.y, 0.25));
    }
    float weight = 1.0;
    if (u_vsc[14].z > 0.0)
    {
        weight = seaShoreWaveWeightAt(fromCentre);
        if (weight > 0.0)
        {
            // Crests pushed in from the seaward side stay out of the strip.
            float held = seaShoreWaveWeightAt(fromCentre + offset.xz);
            vec3 k3 = vec3(held, 1.0, held);
            offset *= k3;
            alongX *= k3;
            alongZ *= k3;
        }
        offset *= weight;
        alongX *= weight;
        alongZ *= weight;
    }
    shore = vec4(share * weight, weight, shore.zw * weight);
}
#else
#define SEA_SHORE_PARAM
#define SEA_SHORE_ARG
#endif

// The displacement of the still point `local` by the three cascades at registers first .. first + 2 (the main one
// sampled as seaMainCascade with first + 5, first + 6 when those give a cell size), the displaced surface's unit
// normal (storm::sea::ocean::SurfacePoint::Normal) and the main cascade's whitecaps there; `coordinates` and `warp` as
// seaMainCascade's (the main cascade's plain sample coordinates and no push when it is sampled as the others).
vec3 seaField(vec2 local, int first, out vec3 normal, out float foam, out vec4 coordinates, out vec4 warp SEA_SHORE_PARAM)
{
    vec3 offset = vec3_splat(0.0);
    vec3 alongX = vec3_splat(0.0);
    vec3 alongZ = vec3_splat(0.0);
    foam = 0.0;
    vec4 mainCascade = u_vsc[first + 1];
    coordinates = vec4((local * mainCascade.x + mainCascade.yz) / float(textureSize(s_vtex, 0).x), 0.0, 0.0);
    warp = vec4_splat(0.0);
    // The coarsest cascade's foam is the long waves' crest foam, which the pixel shader reads apart.
    float crest = 0.0;
    seaCascade(local, u_vsc[first], offset, alongX, alongZ, crest);
#ifdef SEA_SHORE
    float island = seaIslandWeight(local);
    offset *= island;
    alongX *= island;
    alongZ *= island;
#endif
    if (u_vsc[first + 5].y > 0.0 && mainCascade.w >= 0.0)
        seaMainCascade(local, mainCascade, u_vsc[first + 5], u_vsc[first + 6], offset, alongX, alongZ, foam,
                       coordinates, warp);
    else
        seaCascade(local, mainCascade, offset, alongX, alongZ, foam);
    seaCascade(local, u_vsc[first + 2], offset, alongX, alongZ, foam);
#ifdef SEA_SHORE
    seaSurfDisplace(local, offset, alongX, alongZ, shore);
#endif
    normal = normalize(cross(vec3(alongZ.x, alongZ.y, 1.0 + alongZ.z), vec3(1.0 + alongX.x, alongX.y, alongX.z)));
    return offset;
}

// The sea's surface at the still point `local` (metres from the mesh's origin, x and z): `pos` as the sea's vertex
// position (world minus the sea's vertex offset), its `normal`, its whitecaps' `foam` and the main cascade's
// `coordinates` and `warp` for the pixel shader (seaMainCascade).
void seaSurface(vec2 local, out vec4 pos, out vec3 normal, out float foam, out vec4 coordinates, out vec4 warp
                SEA_SHORE_PARAM)
{
    vec2 toCamera = local - u_vsc[8].xy;
    vec3 offset = vec3_splat(0.0);
    normal = vec3(0.0, 1.0, 0.0);
    foam = 0.0;
    if (dot(toCamera, toCamera) <= u_vsc[8].z)
        offset = seaField(local, 4, normal, foam, coordinates, warp SEA_SHORE_ARG);
    else
    {
        seaMainPixelCoordinates(local, 4, coordinates, warp);
#ifdef SEA_SHORE
        seaShoreWeights(local, shore);
#endif
    }
    vec2 xz = local + offset.xz + u_vsc[7].xy;
    pos = vec4(xz.x, u_vsc[7].z + offset.y, xz.y, 1.0);
}

#ifdef SEA_SHORE
// The sea's surface that stands over the point `target` (the sea's drawn coordinates: world minus its vertex offset),
// as Caribbean Legend's shore finds it: the still point the choppy displacement carries onto `target`, by four steps
// back along its error (the grid displaced forward folds where the breakers push their crests over the slower water
// behind). Its height above the still level (u_vsc[7].z).
float seaStandingHeight(vec2 target)
{
    vec2 source = target;
    vec4 pos, coordinates, warp;
    vec3 normal;
    float foam;
    vec4 shore;
    for (int i = 0; i < 4; ++i)
    {
        shore = vec4(1.0, 1.0, 0.0, 0.0);
        seaSurface(source - u_vsc[7].xy, pos, normal, foam, coordinates, warp, shore);
        vec2 error = pos.xz - target;
        if (dot(error, error) < 0.0001)
            break;
        if (i < 3)
            source -= error * 0.75;
    }
    return pos.y - u_vsc[7].z;
}
#endif

// The port's vertex registers v0 (position) and v1 (normal) from its stage inputs (which only main() can name,
// storm_common.sh): displaced here from the flat grid, or as the CPU wrote them (c8.w = 0: the CPU surface carries
// no foam, so its sea has no whitecaps until the self-check passed); `still` the point of the still water.
void seaVertex(vec4 position, vec3 inNormal, vec2 still, out vec4 v0, out vec4 v1, out float foam,
               out vec4 coordinates, out vec4 warp SEA_SHORE_PARAM)
{
    foam = 0.0;
    if (u_vsc[8].w != 0.0)
    {
        vec3 normal;
        seaSurface(position.xz, v0, normal, foam, coordinates, warp SEA_SHORE_ARG);
        v1 = vec4(normal, 1.0);
    }
    else
    {
        v0 = position;
        v1 = vec4(inNormal, 1.0);
        seaMainPixelCoordinates(still, 4, coordinates, warp);
#ifdef SEA_SHORE
        seaShoreWeights(still, shore);
#endif
    }
}

#endif
