// The hulls' wakes on the Sea2 pixel shader (effects::Host::prepare_sea sets everything here): the target of
// fx::SeaWakes (fx/include/storm/fx/sea_wakes.hpp) around the camera, the churned water of the hulls (R foam, G how
// much it calms the sea, 0..1): foam and a smoother band on the pixels. Positions are those of the sea's vertices
// (a_position: world minus the sea's own camera offset, small numbers).
#ifndef SEA_WAKES_SH
#define SEA_WAKES_SH
#include "sea_wakes_math.sh"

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
