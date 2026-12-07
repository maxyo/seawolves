$input v_texcoord0, v_texcoord1, v_texcoord2
// One foam patch a hull laid on the water (render::EffectsShipFoamPatch), written into the ship wake target's foam (B)
// with the blend 1 - (1 - a)(1 - b), so overlapping patches thicken without passing full foam. The patch reads one cell
// of the 8 x 8 atlas of patch shapes (the cell by its seed, the shape in the green channel; u runs aft, v outboard),
// its outline bent by two waves that move with its age and its edges softened; a tiling noise in the patch's own
// frame eats it away, more as it ages; the stern's patches are sharper, a bow patch thins towards the hull. Its
// clearness 1 - density is raised to the settings' strength, then the target's fade towards its border (as
// fs_ship_wake.sc) applies.
// u_shipFoam: [0] xy the square's centre from the wake's centre (metres), z its side (metres), w texels a side;
// [1] x the strength (the power), y the breakup (how much the noise eats), zw the square's corner in the target
// (gl_FragCoord, texels).
#include "storm_common.sh"

SAMPLER2D(s_foamAtlas, 0);
SAMPLER2D(s_foamBreakup, 1);
uniform vec4 u_shipFoam[2];

void main()
{
    vec2 p = u_shipFoam[0].xy + ((gl_FragCoord.xy - u_shipFoam[1].zw) / u_shipFoam[0].w - 0.5) * u_shipFoam[0].z;
    vec2 axis = v_texcoord0.zw;
    vec2 d = p - v_texcoord0.xy;
    vec2 local = vec2(dot(d, axis), dot(d, vec2(-axis.y, axis.x))) / max(v_texcoord1.xy, vec2_splat(0.001)); // -1..1
    if (abs(local.x) >= 1.0 || abs(local.y) >= 1.0)
        discard;
    float seed = v_texcoord1.w;
    float life = v_texcoord2.x;
    float phase = 6.283 * seed + 0.48 * v_texcoord2.y;
    bool stern = v_texcoord2.z > 0.5;
    // the outline: v from the patch's head, both coordinates swayed by waves along the other
    vec2 at = 0.5 - 0.5 * local;
    float q = 0.89 - at.y;
    float fold = smoothstep(0.0, 1.0, q);
    float v = q - (0.10 * sin(7.0 * at.x + phase) + 0.065 * sin(14.0 * at.x - 6.283 * seed)) * fold;
    float u = at.x - 0.15 * v + 0.11 * sin(5.5 * v + phase) * fold;
    float window = smoothstep(0.0, 0.13, u) * smoothstep(0.0, 0.13, 1.0 - u) * smoothstep(0.0, 0.16, 1.0 - v);
    // the cell's texels only: the bilinear filter does not reach the neighbouring cells
    float cell = floor(min(seed, 0.99999) * 64.0);
    vec2 inner = clamp(vec2(u, 0.89 - v), vec2_splat(1.0 / 256.0), vec2_splat(255.0 / 256.0));
    float shape = texture2D(s_foamAtlas, (vec2(mod(cell, 8.0), floor(cell / 8.0)) + inner) / 8.0).g;
    float noise = texture2D(s_foamBreakup, vec2(u, v) * 0.46 + seed).r;
    float loss = (0.025 + 0.06 * life) * noise * u_shipFoam[1].y / 0.55;
    float density = max(pow(shape, stern ? 1.48 : 1.25) - loss, 0.0) * window * v_texcoord1.z;
    if (!stern)
        density *= mix(0.52, 1.0, smoothstep(-0.2, 0.65, local.y));
    density = 1.0 - pow(max(1.0 - clamp(density, 0.0, 0.97), 0.03), u_shipFoam[1].x);
    vec2 square = (p - u_shipFoam[0].xy) / u_shipFoam[0].z + 0.5;
    float edge = min(min(square.x, 1.0 - square.x), min(square.y, 1.0 - square.y));
    gl_FragColor = vec4(0.0, 0.0, density * smoothstep(0.0, 0.08, edge), 0.0);
}
