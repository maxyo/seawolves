// Terrain blending (Caribbean Legend's terrain_blending, src/effects/terrain_clip.hpp): an object's foot takes the
// colour and roughness of the ground it meets, read from the ground's clip seen from above. Block TERRAIN of the
// material programs (fs_ff_pbr.sc), plain static materials only: the clip takes the bone palette's unit.
#ifndef FF_TERRAIN_SH
#define FF_TERRAIN_SH

SAMPLER2DARRAY(s_fxTerrainClip, 13); // point sampled; layer 0 colour (gamma 2) + roughness, 1 normal x, z + height,
                                     // 2 occlusion
// [0] x, z of the clip's smallest corner (world), 1 / its side, its base height (world y)
// [1] the object's height, strength, noise and depth (render::EffectsTerrainBlending)
// [2] x its preserve_luminance, y the clip's height range, z its texels per side, w 1 = its rows run against z
uniform vec4 u_fxTerrain[3];

// Value noise at whole-number cells (0..1).
float ffTerrainHash(vec2 p)
{
    vec3 q = fract(vec3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

float ffTerrainNoise(vec2 p)
{
    vec2 cell = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(ffTerrainHash(cell), ffTerrainHash(cell + vec2(1.0, 0.0)), f.x),
               mix(ffTerrainHash(cell + vec2(0.0, 1.0)), ffTerrainHash(cell + vec2(1.0, 1.0)), f.x), f.y);
}

// The clip's four texels around world xz and the weights between them; false outside the clip.
bool ffClipTexels(vec2 xz, out vec2 corner, out vec2 f)
{
    vec2 uv = (xz - u_fxTerrain[0].xy) * u_fxTerrain[0].z;
    if (any(lessThan(uv, vec2_splat(0.0))) || any(greaterThanEqual(uv, vec2_splat(1.0))))
        return false;
    if (u_fxTerrain[2].w > 0.5)
        uv.y = 1.0 - uv.y;
    vec2 t = uv * u_fxTerrain[2].z - 0.5;
    corner = floor(t);
    f = t - corner;
    return true;
}

vec4 ffClipTexel(vec2 texel, float layer)
{
    vec2 at = (clamp(texel, vec2_splat(0.0), vec2_splat(u_fxTerrain[2].z - 1.0)) + 0.5) / u_fxTerrain[2].z;
    return texture2DArrayLod(s_fxTerrainClip, vec3(at, layer), 0.0);
}

vec4 ffClipBilinear(vec2 corner, vec2 f, float layer)
{
    return mix(mix(ffClipTexel(corner, layer), ffClipTexel(corner + vec2(1.0, 0.0), layer), f.x),
               mix(ffClipTexel(corner + vec2(0.0, 1.0), layer), ffClipTexel(corner + vec2(1.0, 1.0), layer), f.x), f.y);
}

// The ground under world xz: its height (world y) and normal; false where the clip holds no ground there.
bool ffClipGround(vec2 xz, out float height, out vec3 normal)
{
    vec2 corner;
    vec2 f;
    height = 0.0;
    normal = vec3(0.0, 1.0, 0.0);
    if (!ffClipTexels(xz, corner, f))
        return false;
    vec4 a = ffClipTexel(corner, 1.0), b = ffClipTexel(corner + vec2(1.0, 0.0), 1.0);
    vec4 c = ffClipTexel(corner + vec2(0.0, 1.0), 1.0), d = ffClipTexel(corner + vec2(1.0, 1.0), 1.0);
    vec4 h = vec4(a.z, b.z, c.z, d.z) * 65280.0 + vec4(a.w, b.w, c.w, d.w) * 255.0; // 0: no ground
    if (any(lessThan(h, vec4_splat(0.5))))
        return false;
    float level = mix(mix(h.x, h.y, f.x), mix(h.z, h.w, f.x), f.y);
    height = u_fxTerrain[0].w + (level - 1.0) / 65534.0 * u_fxTerrain[2].y;
    vec2 n = mix(mix(a.xy, b.xy, f.x), mix(c.xy, d.xy, f.x), f.y) * 2.0 - 1.0;
    normal = vec3(n.x, sqrt(max(1.0 - dot(n, n), 0.0)), n.y);
    return true;
}

// How much of the ground the object takes at world position `pw` with world normal `nw` (their formula: within the
// noisy edge of the ground, down to the depth under it, at most the strength), and the ground's colour as drawn
// (light), roughness and occlusion there, read where the object's side unfolds onto the ground.
float ffTerrainBlend(vec3 pw, vec3 nw, out vec3 colour, out float roughness, out float occlusion)
{
    colour = vec3_splat(0.0);
    roughness = 1.0;
    occlusion = 1.0;
    float groundY;
    vec3 groundN;
    if (!ffClipGround(pw.xz, groundY, groundN))
        return 0.0;
    vec4 s = u_fxTerrain[1];
    float edge = max(0.0001, s.x * mix(1.0 - s.z, 1.0 + s.z, ffTerrainNoise((pw.xz + pw.y * vec2(0.37, 0.73)) * 5.0)));
    float signedDistance = (pw.y - groundY) * groundN.y;
    float distance = abs(signedDistance);
    if (distance >= max(edge, s.w))
        return 0.0;
    float amount = (1.0 - smoothstep(0.0, edge, distance)) * smoothstep(-s.w, -s.w * 0.5, signedDistance) * s.y;
    if (amount <= 0.0001)
        return 0.0;
    vec3 sideways = nw - groundN * dot(nw, groundN);
    float side = length(sideways);
    vec3 unfold = side > 0.0001 ? sideways / side * smoothstep(0.0, 0.7, side) : vec3_splat(0.0);
    vec3 mapped = pw - groundN * signedDistance + unfold * signedDistance;
    vec2 corner;
    vec2 f;
    if (!ffClipTexels(mapped.xz, corner, f))
        return 0.0;
    vec4 ground = ffClipBilinear(corner, f, 0.0);
    colour = fxDecode(ground.rgb);
    roughness = ground.a;
    occlusion = ffClipBilinear(corner, f, 2.0).r;
    return amount;
}
#endif
