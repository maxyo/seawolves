// The hulls' wakes on the Sea2 pixel shader (effects::Host::prepare_sea sets everything here): the target of
// fx::SeaWakes (fx/include/storm/fx/sea_wakes.hpp) around the camera, the churned water of the hulls (R foam, G how
// much it calms the sea, 0..1): foam and a smoother band on the pixels. Positions are those of the sea's vertices
// (a_position: world minus the sea's own camera offset, small numbers).
#ifndef SEA_WAKES_SH
#define SEA_WAKES_SH
#include "sea_wakes_math.sh"
#include "sea_noise.sh"

SAMPLER2D(s_seaWake, 12); // the shim's stage-3 volume unit: Sea2's stage 3 is a cube (unit 11)
// A game's FFT ship wake (effects::ShipWake): RG the surface's rise along world x and z, B the crest foam, A the
// height (metres), in one rectangle of the target; the ships' foam patches drawn again at fine texels (their foam in
// B) in another. The emission's unit: Sea2's stage 2 is a cube (unit 7).
SAMPLER2D(s_seaShip, 2);
// [0] xy: wake target uv at the sea's vertex origin, z: 1 / metres it covers, w: 1 = wakes drawn this frame
// [1] xy: foam texture uv at the sea's vertex origin, z: foam texture repeats per metre, w: 0
// [2] rgb: the sun's light on the level sea (its colour times the sine of its height; 0 while clouds hide it)
// [3] xy: the ship wake's uv at the sea's vertex origin, z: 1 / metres it covers (0: none this frame)
// [4] rgb: the hour's fresh ship foam (linear), w: its opacity
// [5] xy: the ship foam pattern's uv at the sea's vertex origin, z: its repeats per metre, w: 1 = the foam is the
//     ships' patches (render::EffectsShipFoam), drawn with their own pattern
// [6] the ship wake's rectangle in its target: xy its size, zw its corner (target uv)
// [7] xy the patches' detail square's uv at the sea's vertex origin, z 1 / metres it covers (0: none this frame)
// [8] the detail square's rectangle in the target: xy its size, zw its corner (target uv)
// [9] x, y the eye distances over which the sea goes from the detail square to the ship wake's foam
// [10] rgb: the hour's old foam of the patches (linear), w: how strongly the bubbles under them tint the water
uniform vec4 u_seaWake[11];
// A game's swash (effects::SwashChart): its chart copied into a third rectangle of s_seaShip's target, three blocks of
// rows of the same texels (fs_swash_chart.sc): [0] the water's and the ground's heights above the still level, the
// foam the water carries, 1; [1] the last frame's foam, its film, the film, the speed; each times the coverage.
// [0] xy the chart's uv at the sea's vertex origin, z 1 / metres it covers (0: none this frame), w the share of a
//     step the frame's seconds make (the sea leans from the last foam to the new by it)
// [1] the chart's rectangle in the target: xy its size, zw its corner (target uv)
// [2] x the swash's opacity, y the sheet's foam amount, z 1 / metres of its pattern, w the rim's width at the waterline
// [3] rgb the foam's pigment (lit by the sky and the sun), w the strength of the sheet's relief
// [4] x the reach (metres from the eye), yz the sea's vertex origin (world x, z)
uniform vec4 u_seaSwash[5];

// The wakes at `pos` (the sea's vertex position: world minus its vertex origin): x the foam of the churned water
// behind and beside the hulls, y how much that water calms the sea's own small waves (0..1); zero where the target
// holds none or ends.
vec2 seaWake(vec2 pos)
{
    if (u_seaWake[0].w <= 0.0)
        return vec2_splat(0.0);
    vec2 uv = pos * u_seaWake[0].z + u_seaWake[0].xy;
    return texture2DLod(s_seaWake, uv, 0.0).rg * seaWakeReach(uv.x, uv.y);
}

// The foam texture's uv at `pos`: in world metres (the sea's vertex origin moves with the camera).
vec2 seaWakeFoamUv(vec2 pos)
{
    return pos * u_seaWake[1].z + u_seaWake[1].xy;
}

// From the uv of a square (0..1) to the target's uv of its rectangle `rect` (xy its size, zw its corner), kept half a
// texel inside it so the filter reads none of its neighbours'.
vec2 seaShipRect(vec2 uv, vec4 rect)
{
    vec2 inset = 0.5 / (rect.xy * vec2(textureSize(s_seaShip, 0)));
    return clamp(uv, inset, 1.0 - inset) * rect.xy + rect.zw;
}

// The ship wake at `pos` (as seaWake): the surface's rise along x and z, the foam, the height (the target fades them
// out towards its border); zero outside its square.
vec4 seaShipWake(vec2 pos)
{
    if (u_seaWake[3].z <= 0.0)
        return vec4_splat(0.0);
    vec2 uv = pos * u_seaWake[3].z + u_seaWake[3].xy;
    if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0)
        return vec4_splat(0.0);
    return texture2DLod(s_seaShip, seaShipRect(uv, u_seaWake[6]), 0.0);
}

// The swash's chart at its uv `uv` (0..1 over its square) in block `block` (0 the surface, 1 the motion): filtered,
// held half a texel inside the block so the filter reads none of the next.
vec4 seaSwashChart(vec2 uv, float block)
{
    vec2 texels = u_seaSwash[1].xy * vec2(textureSize(s_seaShip, 0));
    vec2 inset = 0.5 / vec2(texels.x, texels.y / 3.0);
    vec2 inside = clamp(uv, inset, 1.0 - inset);
    return texture2DLod(s_seaShip, vec2(inside.x, (inside.y + block) / 3.0) * u_seaSwash[1].xy + u_seaSwash[1].zw,
                        0.0);
}

// How far the ground stands above the water at the chart's `uv`, against `level` (the same at the pixel's texel); 0
// where the chart holds no column.
float seaSwashRise(vec2 uv, float level)
{
    vec4 s = seaSwashChart(uv, 0.0);
    return s.a > 0.003 ? (s.g - s.r) / s.a - level : 0.0;
}

vec2 seaSwashTurn(vec2 p)
{
    return vec2(0.8 * p.x - 0.6 * p.y, 0.6 * p.x + 0.8 * p.y);
}

// The foam sheet the swash carries at `p` (metres over the pattern's size), the water running `inward` (unit), `layer`
// how thick the sheet is (0..1): x its body (holes where the water shows
// through), y its folds, z its bubbles. Broad lumps, folded ribbons around open pockets and burst bubbles, the finer
// of them averaged out where the pixel's `footprint` (metres) spans them.
vec3 seaSwashSheet(vec2 p, vec2 inward, float footprint, float layer)
{
    vec2 lateral = vec2(-inward.y, inward.x);
    float coarse = seaValueNoise(seaSwashTurn(p * 1.24));
    float eddy = seaValueNoise(seaSwashTurn(p.yx * 1.83) + vec2(5.2, 0.9));
    vec2 q = p + inward * ((coarse - 0.5) * 0.53) + lateral * ((eddy - 0.5) * 0.37);
    vec2 flow = q + inward * (0.32 * dot(q - p, lateral));
    float fold = mix(0.5, seaValueNoise(seaSwashTurn(flow * 3.35)), 1.0 - smoothstep(0.10, 0.27, footprint));
    float detail = 1.0 - smoothstep(0.025, 0.10, footprint);
    float bubbles = 0.5;
    float flecks = 0.5;
    if (detail > 0.0)
    {
        bubbles = mix(0.5, seaValueNoise(seaSwashTurn(p.yx * 9.0) + vec2(0.72, -1.05) * fold), detail);
        float fine = 1.0 - smoothstep(0.009, 0.034, footprint);
        if (fine > 0.0)
            flecks = mix(0.5, seaValueNoise(p * 30.0 + vec2(0.74, 0.41) * bubbles), fine);
    }
    float core = smoothstep(0.38, 0.77, layer + (coarse - 0.5) * 0.52);
    float thickness = 0.54 * coarse + 0.28 * fold + 0.18 * eddy;
    float opening = smoothstep(layer * 0.57 + 0.03, layer * 0.57 + 0.23, thickness + (bubbles - 0.5) * 0.26);
    float width = mix(0.035, 0.20, core);
    float ribbon =
        1.0 - smoothstep(width, width + 0.12, abs(fold - (0.43 + 0.32 * (eddy - 0.5)) + (bubbles - 0.5) * 0.19));
    float aerated = (1.0 - opening) * (0.36 + 0.64 * core);
    aerated += (1.0 - aerated) * ribbon * mix(0.24, 0.75, core);
    float pores = smoothstep(0.54, 0.78, bubbles * 0.72 + flecks * 0.28);
    return vec3(aerated * (0.82 + 0.15 * flecks - pores * (0.72 - 0.34 * core)), fold, bubbles);
}

// The swash's foam on the water at `pos` (the sea's vertex position), its surface `height` metres above the still
// level, `distance` metres from the eye, the pixel spanning `footprint` metres; `inward` the surf's shoreward
// direction (zero outside its band: the ground's rise stands for it), `phase` the breakers' clock (radians). The
// sheet where the water runs thin over the ground, thicker as it carries more foam, and a rim along the waterline
// where the ground is steep enough to hold one. 0 where the chart holds nothing.
float seaSwash(vec2 pos, float height, float distance, float footprint, vec2 inward, float phase)
{
    float reach = u_seaSwash[4].x;
    if (u_seaSwash[0].z <= 0.0 || distance >= reach)
        return 0.0;
    vec2 uv = pos * u_seaSwash[0].z + u_seaSwash[0].xy;
    if (uv.x < 0.0 || uv.y < 0.0 || uv.x >= 1.0 || uv.y >= 1.0)
        return 0.0;
    vec4 surface = seaSwashChart(uv, 0.0);
    if (surface.a < 0.003)
        return 0.0;
    vec3 state = surface.rgb / surface.a;
    // The water's depth over the chart's ground under the pixel: none on the dry side, none in open water.
    float depth = height - state.g;
    if (depth < -0.15 || depth >= 0.60)
        return 0.0;
    depth = max(depth, 0.0);
    float weight = surface.a * (1.0 - smoothstep(0.64 * reach * reach, reach * reach, distance * distance));
    if (weight < 0.003)
        return 0.0;
    vec4 motion = seaSwashChart(uv, 1.0) / surface.a;
    float mass = clamp(mix(motion.x, state.b, u_seaSwash[0].w), 0.0, 1.0);

    float rimWidth = u_seaSwash[2].w;
    if (rimWidth > 0.0 && depth < 0.27)
    {
        float texel = u_seaSwash[1].x * float(textureSize(s_seaShip, 0).x);
        vec2 step = vec2(1.0 / texel, 0.0);
        float level = state.g - state.r;
        vec2 rise = vec2(seaSwashRise(uv + step, level) - seaSwashRise(uv - step, level),
                         seaSwashRise(uv + step.yx, level) - seaSwashRise(uv - step.yx, level));
        vec2 slope = 0.5 * rise * texel * u_seaSwash[0].z;
        if (dot(inward, inward) < 0.01)
            inward = slope;
        rimWidth *= min(0.065, (0.11 + 0.45 * min(footprint, 0.08)) * length(slope));
    }
    else
        rimWidth = 0.0;
    inward /= max(length(inward), 0.001);
    vec2 lateral = vec2(-inward.y, inward.x);
    vec2 world = pos + u_seaSwash[4].yz;
    float sway = phase + dot(world, vec2(0.083, 0.121));
    vec2 p = (world - inward * (0.40 * sin(sway)) + lateral * (0.055 * cos(sway))) * u_seaSwash[2].z;
    float layer = clamp(0.24 + 0.80 * mass + 0.32 * (1.0 - smoothstep(0.02, 0.26, depth)), 0.0, 1.0);
    vec3 sheet = seaSwashSheet(p, inward, footprint, layer);
    float body = sheet.x * (0.44 + 0.56 * smoothstep(0.02, 0.24, mass)) * (1.0 - smoothstep(0.22, 0.60, depth));
    float rim = rimWidth > 0.0 ? 1.0 - smoothstep(rimWidth * 0.18, rimWidth * (0.78 + 0.58 * sheet.y), depth) : 0.0;
    return mix(clamp(body * u_seaSwash[2].y, 0.0, 1.0), 0.95 + 0.04 * sheet.z, rim) * weight * u_seaSwash[2].x;
}

// The ships' foam patches at `pos` from the detail square, `distance` metres from the eye (fs_ship_foam.sc): x the
// bubbles under them, y their foam times its freshness, z their foam; w how much it stands for the ship wake's own
// (0 outside the square or beyond the eye distances; faded towards both).
vec4 seaShipFoamDetail(vec2 pos, float distance)
{
    if (u_seaWake[7].z <= 0.0)
        return vec4_splat(0.0);
    vec2 uv = pos * u_seaWake[7].z + u_seaWake[7].xy;
    vec2 off = abs(uv - 0.5);
    float weight = (1.0 - smoothstep(0.4, 0.49, max(off.x, off.y))) *
                   (1.0 - smoothstep(u_seaWake[9].x, u_seaWake[9].y, distance));
    if (weight <= 0.0)
        return vec4_splat(0.0);
    return vec4(texture2DLod(s_seaShip, seaShipRect(uv, u_seaWake[8]), 0.0).rgb, weight);
}

// The ship foam pattern's uv at `pos`: in world metres.
vec2 seaShipFoamUv(vec2 pos)
{
    return pos * u_seaWake[5].z + u_seaWake[5].xy;
}

#endif
