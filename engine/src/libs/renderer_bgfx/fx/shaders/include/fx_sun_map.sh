// The sun's shadow maps (fx/shadows.hpp): one D16 array on sampler stage 15 (fx::kShadowMapStage). Layer 0 the
// place's still geometry (still slot 0), layer 1 the moving casters (every frame), layer 2 (where a place asks for it)
// the still geometry past the region, coarser; while the sun moves a second still slot (layer 2, or 3 with the far
// one) and its far layer (4). One basis: every layer's uv is the receivers' slanted by its direction (its uv plus the
// depth from the anchor's plane, the range's middle, times its slant), the dynamic and far layers' then scaled and
// shifted. Included by fx_lighting.sh (FX_LIGHT_SHADOW: lit receivers read all) and by the fixed-function ground
// variant (fs_ff_dyn: the moving casters only).
#ifndef FX_SUN_MAP_SH
#define FX_SUN_MAP_SH

SAMPLER2DARRAYSHADOW(s_fxShadowMap, 15);
// [0] x: one texel in uv, y: shadow strength, z: the static layer's normal offset in view units, w: its depth bias
// [1] x, yz: the dynamic layer's uv = static uv * x + yz, w: its depth bias for receivers that cast into it
// [2] x: the dynamic layer's normal offset, y: how the still layers are read: 0 they hold no casters, 1 the preset's
//     filter, 2 fxSunTent (the game's data asks for filtered edges); z: a moving caster's shadow can
//     reach this draw, w: facing scale (the light-space depth of a unit normal times it: 1 facing the sun)
// [3] x: a ground receiver's light without the sun over its light with it, y: the weight of still slot 1 (0: slot 0
//     alone), z: 1 = this draw is a ground receiver (baked variants); w: the far layer's uv = (static uv - 0.5) * w +
//     0.5, and its texel over the static one's is 1 / w (0: no far layer)
// [4] xy: still slot 0's slant (uv per unit of depth from the anchor's plane), zw: slot 1's; the dynamic layer's is
//     their blend by [3].y
// [5..7] the rows of the turn from view space into the static layer's unslanted uv and depth (fxShadowSpace)
uniform vec4 u_fxShadow[8];

// A view-space point (w 1) or direction (w 0) in the static layer's unslanted uv and depth.
vec3 fxShadowSpace(vec4 v)
{
    return vec3(dot(u_fxShadow[5], v), dot(u_fxShadow[6], v), dot(u_fxShadow[7], v));
}

// A ground receiver is not in the dynamic layer: its tap needs only the depth format's own step (D16, x4).
#define FX_SUN_GROUND_STEP (4.0 / 65535.0)

// A layer's uv of a receiver's coordinate `c` (unslanted uv, depth) along `slant`.
vec2 fxSunSlant(vec3 c, vec2 slant)
{
    return c.xy + (c.z - 0.5) * slant;
}

// The dynamic layer's uv of a receiver's coordinate.
vec2 fxSunDynamicUv(vec3 c)
{
    return fxSunSlant(c, mix(u_fxShadow[4].xy, u_fxShadow[4].zw, u_fxShadow[3].y)) * u_fxShadow[1].x +
           u_fxShadow[1].yz;
}

// Shadows fade out over the last tenth of a layer's square (the dynamic one's: the shadowed region) and of the depth
// range.
float fxSunInside(vec2 uv, float depth)
{
    vec2 edge = abs(uv - vec2_splat(0.5)) * 2.0;
    return clamp((1.0 - max(max(edge.x, edge.y), depth)) * 10.0, 0.0, 1.0);
}

// A layer at `uv`, `depth`: 1 = lit. A 3x3 texel tent of depth comparisons from four hardware-filtered taps, weighted
// so their bilinear footprints add up to the tent: its edge runs over two texels without stair steps (one tap's edge
// spans one texel and shows the texels' squares along a character's or a ship's outline).
float fxSunTent(vec2 uv, float layer, float depth)
{
    float texel = u_fxShadow[0].x; // both layers have the same size
    vec2 t = uv / texel + vec2_splat(0.5);
    vec2 base = floor(t);
    vec2 s = t - base;
    base = (base - vec2_splat(0.5)) * texel;
    vec2 w0 = vec2_splat(3.0) - 2.0 * s;
    vec2 w1 = vec2_splat(1.0) + 2.0 * s;
    vec2 o0 = ((vec2_splat(2.0) - s) / w0 - vec2_splat(1.0)) * texel;
    vec2 o1 = (s / w1 + vec2_splat(1.0)) * texel;
    float lit = w0.x * w0.y * shadow2DArray(s_fxShadowMap, vec4(base + vec2(o0.x, o0.y), layer, depth));
    lit += w1.x * w0.y * shadow2DArray(s_fxShadowMap, vec4(base + vec2(o1.x, o0.y), layer, depth));
    lit += w0.x * w1.y * shadow2DArray(s_fxShadowMap, vec4(base + vec2(o0.x, o1.y), layer, depth));
    lit += w1.x * w1.y * shadow2DArray(s_fxShadowMap, vec4(base + vec2(o1.x, o1.y), layer, depth));
    return lit * (1.0 / 16.0);
}

// A surface that holds its own static light (a lightmap, baked colours) under the moving casters: 1 = untouched.
// `c`: its static layer uv and depth (no offset: it is not in the dynamic layer, so it cannot shadow itself);
// `facing`: 0 turned away from the sun .. 1. The shadow takes the sun's share of the surface's light
// (u_fxShadow[3].x: what is left) wherever it falls, over the shade the surface's own light already shows.
float fxSunGround(vec3 c, float facing)
{
    if (u_fxShadow[2].z < 0.5)
        return 1.0;
    vec2 uvDynamic = fxSunDynamicUv(c);
    // Outside the shadowed region or turned away from the sun no shadow falls: the layer is not read.
    float reach = fxSunInside(uvDynamic, c.z) * u_fxShadow[0].y * facing;
    if (reach <= 0.0)
        return 1.0;
    float dark = 1.0 - fxSunTent(uvDynamic, 1.0, c.z - FX_SUN_GROUND_STEP);
    dark *= reach;
    return 1.0 - dark * (1.0 - u_fxShadow[3].x);
}

#endif
