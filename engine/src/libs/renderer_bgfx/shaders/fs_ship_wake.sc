$input v_texcoord0
// A game's FFT ship wake (src/effects/ship_wake.cpp): per texel of the square around the player's ship,
// the waves of every hull's emitter summed (the sea's storm::sea::BuildShipWakeEmitter: the bow's V, the stern's
// arms, the keel's wash) and the foam on their crests and along the hull's waterline, the strongest of them. Each
// ridge has a cubed parabola across it, its waves no narrower than the target carries (sea_wakes_math.sh
// shipWakeCarried), and rises, holds and decays along its arm, as that game's engine shapes them; the contact foam
// fades out within its radius of the waterline. RG the surface's rise along world x and z (central differences over
// the neighbouring texels), B the foam, A the height (metres, times the waves' height scale), all
// faded out towards the square's border: what the sea reads (sea_wakes.sh seaShipWake).
#include "storm_common.sh"
#include "sea_wakes_math.sh"

#define SHIP_WAKE_EMITTERS 16
// [0] xy the target's centre from the emitters' origin (metres), z metres a side, w the emitters; [1] x the waves'
// height scale, y texels a side, z the foam's strength, w the crest's height for full foam; [2] the bow's foam
// strength, width, extra decay, the keel's foam strength; [3] the stern's foam strength, width, extra decay, w the
// contact foam's radius; [4] xy the square's corner in the target (gl_FragCoord, texels); then per emitter its
// thirteen vectors (render::EffectsShipWakeEmitter).
uniform vec4 u_shipWake[5 + 13 * SHIP_WAKE_EMITTERS];

#define WAKE(i, k) u_shipWake[5 + 13 * (i) + (k)]

// Along an arm `aft` metres behind its start: risen over its first width (or 15 % of its length), faded over its
// last fifth, decaying exponentially by `decay` over its length.
float wakeEnvelope(float aft, float length, float width, float decay)
{
    float t = aft / length;
    return smoothstep(0.0, min(width, length * 0.15), aft) * (1.0 - smoothstep(0.8, 1.0, t)) *
           exp(-decay * clamp(t, 0.0, 1.0));
}

// The waterline's half beam at `u` (0 the stern .. 1 the stem): through its eight stations, closing to nothing at
// the ends.
float wakeHalfBeam(int i, float u)
{
    vec4 a = WAKE(i, 11), b = WAKE(i, 12);
    float x = u * 8.0 - 0.5;
    if (x <= 0.0)
        return a.x * clamp((x + 0.5) * 2.0, 0.0, 1.0);
    if (x >= 7.0)
        return b.w * clamp(1.0 - (x - 7.0) * 2.0, 0.0, 1.0);
    // Between stations k and k + 1 (0..6): the pair's beams picked by k without an array (the HLSL path has none).
    float k = floor(x);
    vec4 lo = k < 4.0 ? a : b;
    vec4 hi = k < 3.0 ? a : b;
    float j = mod(k, 4.0), n = mod(k + 1.0, 4.0);
    float from = dot(lo, vec4(equal(vec4(j), vec4(0.0, 1.0, 2.0, 3.0))));
    float to = dot(hi, vec4(equal(vec4(n), vec4(0.0, 1.0, 2.0, 3.0))));
    return mix(from, to, x - k);
}

vec2 wakeEmitter(int i, vec2 p, float texel)
{
    vec4 bounds = WAKE(i, 10);
    if (p.x < bounds.x || p.y < bounds.y || p.x > bounds.z || p.y > bounds.w)
        return vec2_splat(0.0);
    vec4 pose = WAKE(i, 0), hull = WAKE(i, 1), bow = WAKE(i, 2), stern = WAKE(i, 3), keel = WAKE(i, 4);
    vec4 decay = WAKE(i, 5), shape = WAKE(i, 6), offsets = WAKE(i, 7), geometry = WAKE(i, 8), widths = WAKE(i, 9);
    vec4 foam = u_shipWake[1], bowFoam = u_shipWake[2], sternFoam = u_shipWake[3];
    vec2 d = p - pose.xy;
    float along = dot(d, pose.zw);
    float side = abs(d.x * pose.w - d.y * pose.z);
    float halfLength = 0.5 * hull.x, halfBeam = 0.5 * hull.y;
    float minimumWidth = 0.5 * texel;
    float height = 0.0, crest = 0.0;

    // The bow's V: from the stem (shifted by the tip's offset, eased in over the tip's reach) outwards at the arm's
    // slope, or along the hull's side and its flare as far as the arm follows the hull.
    float aft = halfLength + offsets.x - along;
    float tipReach = max(geometry.y, abs(offsets.w) * 2.0 + 1.0);
    float tipT = clamp((aft + offsets.w) / tipReach, 0.0, 1.0);
    float tipSlope = 1.0 - offsets.w * 6.0 * tipT * (1.0 - tipT) / tipReach;
    aft += offsets.w * (1.0 - tipT * tipT * (3.0 - 2.0 * tipT));
    if (bow.x > 0.0 && aft > 0.0 && aft < geometry.x)
    {
        float hullT = clamp(aft / geometry.y, 0.0, 1.0);
        float hullSide = halfBeam * hullT * hullT * (3.0 - 2.0 * hullT);
        float hullSlope = halfBeam * 6.0 * hullT * (1.0 - hullT) / geometry.y;
        float flare = max(aft - hull.x * shape.x, 0.0);
        float flareT = clamp(flare / geometry.z, 0.0, 1.0);
        float flareBlend = flareT * flareT * (3.0 - 2.0 * flareT);
        float flareSlope = flareBlend + flare * 6.0 * flareT * (1.0 - flareT) / geometry.z;
        float arm = mix(aft * bow.w, hullSide + flare * flareBlend * bow.w, hull.w);
        float slope = mix(bow.w, hullSlope + flareSlope * bow.w, hull.w) * tipSlope;
        float own = bow.y * mix(1.0, widths.x, aft / geometry.x);
        float carried = shipWakeCarried(own, texel), width = max(own, minimumWidth);
        float across = (side - arm) * inversesqrt(1.0 + slope * slope);
        height += bow.x * shipWakeCarriedHeight(own, texel) * shipWakeRidge(across, carried) *
                  wakeEnvelope(aft, geometry.x, carried, decay.x);
        crest = bowFoam.x * shipWakeRidge(across, max(width * bowFoam.y, minimumWidth)) *
                wakeEnvelope(aft, geometry.x, width, decay.x + bowFoam.z) * smoothstep(0.0, foam.w, bow.x * foam.x);
    }

    // The stern's arms: from either quarter (the beam's share they start apart) outwards at their slope.
    aft = -halfLength - offsets.y - along;
    if (stern.x > 0.0 && aft > 0.0 && aft < stern.z)
    {
        float arm = halfBeam * shape.y + aft * stern.w;
        float own = stern.y * mix(1.0, widths.y, aft / stern.z);
        float carried = shipWakeCarried(own, texel), width = max(own, minimumWidth);
        float across = (side - arm) * inversesqrt(1.0 + stern.w * stern.w);
        height += stern.x * shipWakeCarriedHeight(own, texel) * shipWakeRidge(across, carried) *
                  wakeEnvelope(aft, stern.z, carried, decay.y);
        crest = max(crest, sternFoam.x * shipWakeRidge(across, max(width * sternFoam.y, minimumWidth)) *
                               wakeEnvelope(aft, stern.z, width, decay.y + sternFoam.z) *
                               smoothstep(0.0, foam.w, stern.x * foam.x));
    }

    // The keel's wash astern: a crest and a trough behind it along the way, across the widening track.
    aft = -halfLength - offsets.z - along;
    if (keel.x > 0.0 && aft > 0.0 && aft < keel.z)
    {
        float t = aft / keel.z;
        float own = keel.y * mix(1.0, widths.z, t) + aft * keel.w;
        float carried = shipWakeCarried(own, texel), width = max(own, minimumWidth);
        // the crest and the trough lie across the way: their lengths are shares of the arm's, and so is the texel
        float texelShare = texel / keel.z;
        float wash = shipWakeCarriedHeight(widths.w, texelShare) *
                         shipWakeRidge(t - shape.z, shipWakeCarried(widths.w, texelShare)) -
                     shape.w * shipWakeCarriedHeight(geometry.w, texelShare) *
                         shipWakeRidge(t - shape.z - 0.3, shipWakeCarried(geometry.w, texelShare));
        height += keel.x * wash * shipWakeCarriedHeight(own, texel) * shipWakeRidge(side, carried) *
                  wakeEnvelope(aft, keel.z, carried, decay.z);
        crest = max(crest, bowFoam.w * shipWakeRidge(t - shape.z, widths.w) *
                               shipWakeRidge(side, max(width * sternFoam.y, minimumWidth)) *
                               wakeEnvelope(aft, keel.z, width, decay.z + sternFoam.z) *
                               smoothstep(0.0, foam.w, keel.x * foam.x));
    }
    // The hull's contact foam: within its radius of the waterline (beyond the ends, of the stem's and stern's point).
    float contact = 0.0;
    if (decay.w > 0.0)
    {
        float u = (along + halfLength) / hull.x;
        float d = u >= 0.0 && u <= 1.0 ? abs(side - wakeHalfBeam(i, u))
                                       : length(vec2(abs(along) - halfLength, side));
        float radius = u_shipWake[3].w;
        float feather = max(radius * 0.5, minimumWidth);
        contact = (1.0 - smoothstep(max(radius - feather, 0.0), radius + feather, d)) * min(radius / feather, 1.0) *
                  decay.w;
    }
    return vec2(height * hull.z, max(crest * foam.z * hull.z, contact));
}

// The waves' height at `p` (all emitters summed) and the strongest foam there.
vec2 wakeSurface(vec2 p, float texel, int count)
{
    vec2 surface = vec2_splat(0.0);
    for (int i = 0; i < SHIP_WAKE_EMITTERS; ++i)
    {
        if (i >= count)
            break;
        vec2 emitted = wakeEmitter(i, p, texel);
        surface.x += emitted.x;
        surface.y = max(surface.y, emitted.y);
    }
    return surface;
}

// The fade towards the square's border at `p` (as that game's engine fades its target).
float wakeBorder(vec2 p)
{
    vec2 uv = (p - u_shipWake[0].xy) / u_shipWake[0].z + 0.5;
    float edge = min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y));
    return smoothstep(0.0, 0.08, edge);
}

void main()
{
    float size = u_shipWake[1].y;
    float texel = u_shipWake[0].z / size;
    vec2 p = u_shipWake[0].xy + ((gl_FragCoord.xy - u_shipWake[4].xy) / size - 0.5) * u_shipWake[0].z;
    int count = int(u_shipWake[0].w + 0.5);
    float scale = u_shipWake[1].x;
    // The height here and at the neighbouring texels (each faded by its own border), for the slope by central
    // differences over two texels.
    vec2 here = wakeSurface(p, texel, count);
    vec2 dx = vec2(texel, 0.0), dz = vec2(0.0, texel);
    float east = wakeSurface(p + dx, texel, count).x * wakeBorder(p + dx);
    float west = wakeSurface(p - dx, texel, count).x * wakeBorder(p - dx);
    float north = wakeSurface(p + dz, texel, count).x * wakeBorder(p + dz);
    float south = wakeSurface(p - dz, texel, count).x * wakeBorder(p - dz);
    float border = wakeBorder(p);
    gl_FragColor = vec4(vec2(east - west, north - south) * scale / (2.0 * texel), clamp(here.y, 0.0, 1.0) * border,
                        here.x * border * scale);
}
