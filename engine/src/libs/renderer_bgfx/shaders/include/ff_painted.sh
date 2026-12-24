// A painted ground (render::EffectsPaintedGround, render::PaintedVertex): up to four slots of the maps' arrays blended by
// the vertex's weights and the slots' heights, and up to two roads over them. The material programs (fs_ff_pbr.sc) and
// the ground's clip (fs_terrain_clip_painted.sc) draw it. A slot of no weight is not read, so a texel is read
// explicitly with its coordinates' derivatives, taken before the branches.
// Reads: 2 for a slot on the model's coordinates or from above, 4 for one on the world's planes, 2 for a road; at most
// 16 and 4 for the roads.
#ifndef FF_PAINTED_SH
#define FF_PAINTED_SH
#include "fx_common.sh"

SAMPLER2DARRAY(s_fxPaintedColour, 2); // a slot's colour and height, a road's colour and edge mask
SAMPLER2DARRAY(s_fxPaintedNormal, 3); // the normal's x, y, the roughness, the occlusion
// [0..3] the scales of the slots' coordinates
// [4] x, y, z the first layer drawn from above, on the world's planes, of the roads; w the height's strength
uniform vec4 u_fxPainted[5];

#if BGFX_SHADER_LANGUAGE_GLSL
#define FF_ARRAY_GRAD(map, at, dx, dy) textureGrad(map, at, dx, dy)
#else
#define FF_ARRAY_GRAD(map, at, dx, dy) map.m_texture.SampleGrad(map.m_sampler, at, dx, dy)
#endif
// A height-weighted share below this does not read its normal map.
#define FF_PAINTED_LEAST 0.02

// The point's coordinates in each projection and their derivatives.
struct FfPaintedPoint
{
    vec4 flatUv; // xy the model's, zw the world's x, z
    vec4 flatDx;
    vec4 flatDy;
    vec4 wallUv; // xy the world plane the surface faces most, zw the next one
    vec4 wallDx;
    vec4 wallDy;
    float second; // the next plane's share
    vec3 N;
    vec3 gx; // the surface's frame along the screen's x, y (fxReliefFrame)
    vec3 gy;
};

struct FfPainted
{
    vec3 colour; // light
    vec3 N;
    float roughness;
    float occlusion;
};

// The coordinates on the plane across axis `plane` of a point (or its derivatives), seen from the side it faces.
vec2 ffPaintedPlane(vec3 p, vec3 side, float plane)
{
    if (plane < 0.5)
        return vec2(-p.z * side.x, -p.y);
    if (plane < 1.5)
        return vec2(p.x * side.y, p.z);
    return vec2(p.x * side.z, -p.y);
}

// uv: the model's coordinates, Pw, Nw: the point and its unit normal in the world.
FfPaintedPoint ffPaintedPoint(vec2 uv, vec3 Pw, vec3 Nw)
{
    // The ground was painted in a world whose x runs the other way.
    vec3 p = vec3(-Pw.x, Pw.y, Pw.z);
    vec3 n = vec3(-Nw.x, Nw.y, Nw.z);
    vec3 px = dFdx(p);
    vec3 py = dFdy(p);
    FfPaintedPoint at;
    at.flatUv = vec4(uv, p.xz);
    at.flatDx = vec4(dFdx(uv), px.xz);
    at.flatDy = vec4(dFdy(uv), py.xz);
    vec3 side = vec3(n.x < 0.0 ? -1.0 : 1.0, n.y < 0.0 ? -1.0 : 1.0, n.z < 0.0 ? -1.0 : 1.0);
    // Of the three planes the two it faces most: the least one's share is taken off all three, so a plane leaves and
    // enters at no weight.
    vec3 share = n * n;
    share = max(share * share - 0.0001, vec3_splat(0.0));
    share -= vec3_splat(min(share.x, min(share.y, share.z)));
    float first = share.x >= max(share.y, share.z) ? 0.0 : (share.y >= share.z ? 1.0 : 2.0);
    vec3 rest = share * vec3(first < 0.5 ? 0.0 : 1.0, abs(first - 1.0) < 0.5 ? 0.0 : 1.0, first > 1.5 ? 0.0 : 1.0);
    float next = rest.x > max(rest.y, rest.z) ? 0.0 : (rest.y > rest.z || abs(first - 2.0) < 0.5 ? 1.0 : 2.0);
    float nextShare = max(rest.x, max(rest.y, rest.z)) / max(share.x + share.y + share.z, 1e-6);
    at.second = max(nextShare - FF_PAINTED_LEAST, 0.0) / (1.0 - 2.0 * FF_PAINTED_LEAST);
    at.wallUv = vec4(ffPaintedPlane(p, side, first), ffPaintedPlane(p, side, next));
    at.wallDx = vec4(ffPaintedPlane(px, side, first), ffPaintedPlane(px, side, next));
    at.wallDy = vec4(ffPaintedPlane(py, side, first), ffPaintedPlane(py, side, next));
    at.N = Nw;
    at.gx = vec3_splat(0.0);
    at.gy = vec3_splat(0.0);
    return at;
}

float ffPaintedScale(float layer)
{
    float row = floor(layer * 0.25);
    float column = layer - 4.0 * row;
    vec4 pick = vec4(column < 0.5 ? 1.0 : 0.0, abs(column - 1.0) < 0.5 ? 1.0 : 0.0, abs(column - 2.0) < 0.5 ? 1.0 : 0.0,
                     column > 2.5 ? 1.0 : 0.0);
    return dot(u_fxPainted[int(row + 0.5)], pick);
}

// The slot's coordinates (xy, and zw on a second plane of share `second`).
void ffPaintedCoordinates(FfPaintedPoint p, float layer, out vec4 at, out vec4 dx, out vec4 dy, out float second)
{
    second = 0.0;
    if (layer < u_fxPainted[4].x - 0.5)
    {
        at = p.flatUv.xyxy;
        dx = p.flatDx.xyxy;
        dy = p.flatDy.xyxy;
    }
    else if (layer < u_fxPainted[4].y - 0.5)
    {
        at = p.flatUv.zwzw;
        dx = p.flatDx.zwzw;
        dy = p.flatDy.zwzw;
    }
    else
    {
        at = p.wallUv;
        dx = p.wallDx;
        dy = p.wallDy;
        second = p.second;
    }
    float scale = ffPaintedScale(layer);
    at *= scale;
    dx *= scale;
    dy *= scale;
}

vec4 ffPaintedColour(vec2 at, vec2 dx, vec2 dy, float layer)
{
    vec4 texel = FF_ARRAY_GRAD(s_fxPaintedColour, vec3(at, layer), dx, dy);
    return vec4(fxSrgbDecode(texel.rgb), texel.a);
}

// Adds a slot's colour by its weight times its height's; the height-weighted share comes back.
float ffPaintedAdd(FfPaintedPoint p, float layer, float weight, inout vec3 colour)
{
    if (weight < 0.002)
        return 0.0;
    vec4 at;
    vec4 dx;
    vec4 dy;
    float second;
    ffPaintedCoordinates(p, layer, at, dx, dy, second);
    vec4 texel = ffPaintedColour(at.xy, dx.xy, dy.xy, layer);
    if (second > 0.0)
        texel = mix(texel, ffPaintedColour(at.zw, dx.zw, dy.zw, layer), second);
    float share = weight * exp2((texel.a - 0.5) * u_fxPainted[4].w);
    colour += texel.rgb * share;
    return share;
}

// A layer's normal (view space, unit), roughness and occlusion, times `share`.
void ffPaintedMaterial(FfPaintedPoint p, vec2 at, vec2 dx, vec2 dy, float layer, float share, inout vec3 N,
                       inout vec2 material)
{
    vec4 texel = FF_ARRAY_GRAD(s_fxPaintedNormal, vec3(at, layer), dx, dy);
    material += texel.ba * share;
#ifdef FX_LIGHT_NORMALMAP
    N += fxPerturbNormal(p.N, p.gx * dx.x + p.gy * dy.x, p.gx * dx.y + p.gy * dy.y, texel.rg) * share;
#endif
}

void ffPaintedSlot(FfPaintedPoint p, float layer, float share, inout vec3 N, inout vec2 material)
{
    if (share <= 0.0)
        return;
    vec4 at;
    vec4 dx;
    vec4 dy;
    float second;
    ffPaintedCoordinates(p, layer, at, dx, dy, second);
    ffPaintedMaterial(p, at.xy, dx.xy, dy.xy, layer, share * (1.0 - second), N, material);
    if (second > 0.0)
        ffPaintedMaterial(p, at.zw, dx.zw, dy.zw, layer, share * second, N, material);
}

// A road over what lies there: uv across (0..1) and along it, `fade` its edge's as a share of the width, `road` its
// material, 0 none.
void ffPaintedRoad(FfPaintedPoint p, vec2 uv, vec2 dx, vec2 dy, float fade, float road, inout FfPainted ground)
{
    if (road < 0.5)
        return;
    float layer = u_fxPainted[4].z + floor(road + 0.5) - 1.0;
    vec4 texel = ffPaintedColour(uv, dx, dy, layer);
    float cover = texel.a * smoothstep(0.0, max(fade, 1e-4), min(uv.x, 1.0 - uv.x));
    if (cover < 0.004)
        return;
    ground.colour = mix(ground.colour, texel.rgb, cover);
    vec3 N = vec3_splat(0.0);
    vec2 material = vec2_splat(0.0);
    ffPaintedMaterial(p, uv, dx, dy, layer, 1.0, N, material);
#ifdef FX_LIGHT_NORMALMAP
    ground.N = mix(ground.N, N, cover);
#endif
    ground.roughness = mix(ground.roughness, material.x, cover);
    ground.occlusion = mix(ground.occlusion, material.y, cover);
}

// weights: the first three slots' (the fourth has the rest); layers: the four slots'; road: the upper road's uv and the
// lower one's, roadDx, roadDy their derivatives; fades, roads: the upper's and the lower's.
FfPainted ffPainted(FfPaintedPoint p, vec3 weights, vec4 layers, vec4 road, vec4 roadDx, vec4 roadDy, vec2 fades,
                    vec2 roads)
{
    layers = floor(layers + 0.5);
    vec4 share = vec4(weights, max(1.0 - weights.x - weights.y - weights.z, 0.0));
    FfPainted ground;
    ground.colour = vec3_splat(0.0);
    share.x = ffPaintedAdd(p, layers.x, share.x, ground.colour);
    share.y = ffPaintedAdd(p, layers.y, share.y, ground.colour);
    share.z = ffPaintedAdd(p, layers.z, share.z, ground.colour);
    share.w = ffPaintedAdd(p, layers.w, share.w, ground.colour);
    float all = max(dot(share, vec4_splat(1.0)), 1e-6);
    ground.colour /= all;
    share = max(share / all - FF_PAINTED_LEAST, vec4_splat(0.0));
    share /= max(dot(share, vec4_splat(1.0)), 1e-6);
    vec2 material = vec2_splat(0.0);
    ground.N = vec3_splat(0.0);
    ffPaintedSlot(p, layers.x, share.x, ground.N, material);
    ffPaintedSlot(p, layers.y, share.y, ground.N, material);
    ffPaintedSlot(p, layers.z, share.z, ground.N, material);
    ffPaintedSlot(p, layers.w, share.w, ground.N, material);
    ground.roughness = material.x;
    ground.occlusion = material.y;
    ffPaintedRoad(p, road.zw, roadDx.zw, roadDy.zw, fades.y, roads.y, ground);
    ffPaintedRoad(p, road.xy, roadDx.xy, roadDy.xy, fades.x, roads.x, ground);
#ifdef FX_LIGHT_NORMALMAP
    ground.N = normalize(ground.N);
#else
    ground.N = p.N;
#endif
    return ground;
}
#endif
