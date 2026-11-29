// The sea's surface in its vertex port (vs_port_sea2), the coast foam's (vs_port_coastfoam) and the sea's self-check
// (vs_sea_check.sc): the wave field's displacement of a point of the still water and the displaced surface's normal,
// from the samples the CPU made (src/libs/sea/src/ocean_field.cpp, Field::Point: the same bilinear sample and
// derivatives) and the registers of src/libs/sea/include/sea_surface_gpu.hpp.
// c8.w = 0: the CPU displaced the sea's vertices itself (until the self-check passed); they are used as given.
#ifndef SEA_SURFACE_SH
#define SEA_SURFACE_SH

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
// that displacement's derivatives per metre along x and z, and its whitecaps' foam (only the main cascade holds any).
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

// The warp noise's value at an integer cell (sea_gpu::warp_hash: the same integer hash).
vec2 seaWarpHash(vec2 cell)
{
    uvec2 c = uvec2(ivec2(cell));
    uint seed = (c.x * 1597334677u) ^ (c.y * 3812015801u);
    uvec2 v = uvec2(seed, seed ^ 0x9e3779b9u);
    v ^= v >> 16u;
    v *= 0x7feb352du;
    v ^= v >> 15u;
    v *= 0x846ca68bu;
    v ^= v >> 16u;
    return vec2(v >> 8u) * (2.0 / 16777215.0) - vec2_splat(1.0);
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

// The displacement of the still point `local` by the three cascades at registers first .. first + 2 (the main one
// sampled as seaMainCascade with first + 5, first + 6 when those give a cell size), the displaced surface's unit
// normal (storm::sea::ocean::SurfacePoint::Normal) and the whitecaps' foam there; `coordinates` and `warp` as
// seaMainCascade's (the main cascade's plain sample coordinates and no push when it is sampled as the others).
vec3 seaField(vec2 local, int first, out vec3 normal, out float foam, out vec4 coordinates, out vec4 warp)
{
    vec3 offset = vec3_splat(0.0);
    vec3 alongX = vec3_splat(0.0);
    vec3 alongZ = vec3_splat(0.0);
    foam = 0.0;
    vec4 mainCascade = u_vsc[first + 1];
    coordinates = vec4((local * mainCascade.x + mainCascade.yz) / float(textureSize(s_vtex, 0).x), 0.0, 0.0);
    warp = vec4_splat(0.0);
    seaCascade(local, u_vsc[first], offset, alongX, alongZ, foam);
    if (u_vsc[first + 5].y > 0.0 && mainCascade.w >= 0.0)
        seaMainCascade(local, mainCascade, u_vsc[first + 5], u_vsc[first + 6], offset, alongX, alongZ, foam,
                       coordinates, warp);
    else
        seaCascade(local, mainCascade, offset, alongX, alongZ, foam);
    seaCascade(local, u_vsc[first + 2], offset, alongX, alongZ, foam);
    normal = normalize(cross(vec3(alongZ.x, alongZ.y, 1.0 + alongZ.z), vec3(1.0 + alongX.x, alongX.y, alongX.z)));
    return offset;
}

// The sea's surface at the still point `local` (metres from the mesh's origin, x and z): `pos` as the sea's vertex
// position (world minus the sea's vertex offset), its `normal`, its whitecaps' `foam` and the main cascade's
// `coordinates` and `warp` for the pixel shader (seaMainCascade).
void seaSurface(vec2 local, out vec4 pos, out vec3 normal, out float foam, out vec4 coordinates, out vec4 warp)
{
    vec2 toCamera = local - u_vsc[8].xy;
    vec3 offset = vec3_splat(0.0);
    normal = vec3(0.0, 1.0, 0.0);
    foam = 0.0;
    if (dot(toCamera, toCamera) <= u_vsc[8].z)
        offset = seaField(local, 4, normal, foam, coordinates, warp);
    else
        seaMainPixelCoordinates(local, 4, coordinates, warp);
    vec2 xz = local + offset.xz + u_vsc[7].xy;
    pos = vec4(xz.x, u_vsc[7].z + offset.y, xz.y, 1.0);
}

// The port's vertex registers v0 (position) and v1 (normal) from its stage inputs (which only main() can name,
// storm_common.sh): displaced here from the flat grid, or as the CPU wrote them (c8.w = 0: the CPU surface carries
// no foam, so its sea has no whitecaps until the self-check passed); `still` the point of the still water.
void seaVertex(vec4 position, vec3 inNormal, vec2 still, out vec4 v0, out vec4 v1, out float foam,
               out vec4 coordinates, out vec4 warp)
{
    foam = 0.0;
    if (u_vsc[8].w != 0.0)
    {
        vec3 normal;
        seaSurface(position.xz, v0, normal, foam, coordinates, warp);
        v1 = vec4(normal, 1.0);
    }
    else
    {
        v0 = position;
        v1 = vec4(inNormal, 1.0);
        seaMainPixelCoordinates(still, 4, coordinates, warp);
    }
}

#endif
