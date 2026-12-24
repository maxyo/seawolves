// A game's interior light (the INTERIOR block of the interior families; src/effects/lamp_shadows.hpp, "the interior
// light"): its lighting volumes recolour the ambient inside them, the light baked into its probes is added inside
// their volume, and its windows add the daylight (a game lit by its hours lights its interiors so). The probes are the
// room light at unit 8 (s_fxRoomLight of ff_lamps.sh): per grid eight slabs along z, the irradiance's dc (alpha: the
// probe's validity) and its first band along world x, y and z, then the distances to the nearest surfaces in 16
// octahedral bins, four a slab, then a slab for every four windows with how much of each is hidden from the probe, the
// grids one above the other (fx::BuildInteriorTexels). All in absolute world space.
// u_fxInterior[0]: x how many volumes (0: this draw has no interior light), y how many windows, z the first window's row
// u_fxInterior[1]: rgb the sky's colour in the windows, w their intensity (fx::PackInteriorWindows)
// u_fxInterior[2]: xyz one texel of the room light
// then six rows a volume, from row 3 + 6v on:
//   +0..2 the rows of the turn from the world into its box, 0..1 over its size (w the offset)
//   +3 xyz its box size over its fade distance, w the row of its grid of probes (0: none)
//   +4 the ambient inside it: rgb times the ambient's luminance, w times the ambient itself
//   +5 rgb the tint of the windows' light in it, w how many windows its probes' sight is baked for
// four rows a grid: the turn into the probes' box, as a volume's; xyz the probes along its axes, w the texel along z
//   its slabs begin at
// four rows a window: its corners in order, the first one's w the distance from its middle where its light ends, the
//   second one's its index in the probes' sight
#define FF_INTERIOR_VOLUMES 4
#define FF_INTERIOR_WINDOWS 8
#define FF_INTERIOR_VOLUME(v) (3 + 6 * (v))
uniform vec4 u_fxInterior[48];

vec3 ffInteriorBox(int row, vec3 Pw)
{
    vec4 p = vec4(Pw, 1.0);
    return vec3(dot(u_fxInterior[row], p), dot(u_fxInterior[row + 1], p), dot(u_fxInterior[row + 2], p));
}

// 0 outside volume v's box .. 1 its fade distance inside its faces and further (smoothstep).
float ffInteriorCoverage(int v, vec3 Pw)
{
    vec3 box = ffInteriorBox(FF_INTERIOR_VOLUME(v), Pw);
    if (any(lessThan(box, vec3_splat(0.0))) || any(greaterThan(box, vec3_splat(1.0))))
        return 0.0;
    vec3 depth = (0.5 - abs(box - 0.5)) * u_fxInterior[FF_INTERIOR_VOLUME(v) + 3].xyz;
    return smoothstep(0.0, 1.0, min(min(depth.x, depth.y), depth.z));
}

// Texel `slab` of probe `cell` of the room light's `grid` (its fourth row): the exact value at whole probe indices,
// between them the filtered one (a cell within the grid never reaches the next slab).
vec4 ffInteriorProbe(vec4 grid, vec3 cell, float slab)
{
    return texture3D(s_fxRoomLight,
                     vec3(cell.xy + 0.5, grid.w + slab * grid.z + cell.z + 0.5) * u_fxInterior[2].xyz);
}

// The octahedral bin coordinates (0..1) of a direction, the lower hemisphere folded over the corners.
vec2 ffOctahedral(vec3 d)
{
    vec2 uv = d.xy / max(abs(d.x) + abs(d.y) + abs(d.z), 1e-8);
    if (d.z < 0.0)
        uv = (vec2_splat(1.0) - abs(uv.yx)) * mix(vec2_splat(-1.0), vec2_splat(1.0), step(vec2_splat(0.0), uv));
    return uv * 0.5 + 0.5;
}

// Whether `distance` along bin `bin` (may lie one bin outside the 4 x 4 square) is still free space from the probe
// `cell`: the bins across an edge of the octahedron are that edge's bins in reverse order.
float ffProbeFree(vec4 grid, vec3 cell, vec2 bin, float distance, float fade)
{
    vec2 b = clamp(bin, vec2_splat(0.0), vec2_splat(3.0));
    if (bin.x != b.x)
        b.y = 3.0 - b.y;
    if (bin.y < 0.0 || bin.y > 3.0)
        b.x = 3.0 - b.x;
    vec4 row = ffInteriorProbe(grid, cell, 4.0 + b.y);
    float hit = dot(row, vec4(equal(vec4_splat(b.x), vec4(0.0, 1.0, 2.0, 3.0))));
    return 1.0 - smoothstep(hit, hit + fade, distance);
}

// How much of the surface point at `delta` from the probe (taken off along its normal Ng) the probe sees: its bins'
// distances against the point's, interpolated between the four nearest bins. A bin holds the nearest surface over a
// wide cone, so a point seen at a grazing angle is measured by its surface's plane on the facing side; never nearer
// than `nearest`, so the lift off the surface cannot carry the point past a blocker beside it.
float ffProbeSight(vec4 grid, vec3 cell, vec3 delta, vec3 Ng, float nearest, float fade)
{
    float distance = length(delta);
    float plane = -dot(delta, Ng);
    float measured = mix(distance, max(plane, 0.5 * distance), smoothstep(0.0, 0.5, plane / max(distance, 0.001)));
    measured = max(measured, nearest);
    vec2 xy = ffOctahedral(delta) * 4.0 - 0.5;
    vec2 at = floor(xy);
    vec2 f = xy - at;
    float a = ffProbeFree(grid, cell, at, measured, fade);
    float b = ffProbeFree(grid, cell, at + vec2(1.0, 0.0), measured, fade);
    float c = ffProbeFree(grid, cell, at + vec2(0.0, 1.0), measured, fade);
    float d = ffProbeFree(grid, cell, at + vec2(1.0, 1.0), measured, fade);
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

// The size of the box whose turn starts at `row`.
vec3 ffInteriorSize(int row)
{
    return vec3(1.0 / length(u_fxInterior[row].xyz), 1.0 / length(u_fxInterior[row + 1].xyz),
                1.0 / length(u_fxInterior[row + 2].xyz));
}

// The baked light at Pw (geometric normal Ng) for two normals at once, the surface's N and the reflected ray's R: the
// eight probes around the point taken off the surface, weighted trilinearly, by standing in front of the surface and
// by seeing it; a cell with little support fades rather than being amplified.
// `row`: the first of the grid's rows.
void ffInteriorBaked(int row, vec3 Pw, vec3 Ng, vec3 N, vec3 R, out vec3 lightN, out vec3 lightR)
{
    vec4 grid = u_fxInterior[row + 3];
    vec3 dims = grid.xyz;
    vec3 size = ffInteriorSize(row);
    vec3 spacing = size / dims;
    float cellSize = min(min(spacing.x, spacing.y), spacing.z);
    // The free space on the lit side: 0.45 of the smallest cell off the surface, at most 0.8 m.
    vec3 lift = Ng * min(0.45 * cellSize, 0.8);
    vec3 box = ffInteriorBox(row, Pw);
    vec3 coord = clamp(ffInteriorBox(row, Pw + lift) * dims - 0.5, vec3_splat(0.0), dims - 1.0);
    vec3 base = floor(coord);
    vec3 f = coord - base;
    float fade = clamp(0.2 * cellSize, 0.04, 0.4);
    vec3 sumN = vec3_splat(0.0);
    vec3 sumR = vec3_splat(0.0);
    float weights = 0.0;
    for (int corner = 0; corner < 8; ++corner)
    {
        float c = float(corner);
        vec3 side = vec3(mod(c, 2.0), mod(floor(c * 0.5), 2.0), floor(c * 0.25));
        vec3 part = mix(vec3_splat(1.0) - f, f, side);
        float weight = part.x * part.y * part.z;
        vec3 cell = min(base + side, dims - 1.0);
        vec4 dc = ffInteriorProbe(grid, cell, 0.0);
        weight *= dc.a;
        if (weight <= 0.0)
            continue;
        vec3 inBox = (box - (cell + 0.5) / dims) * size;
        vec3 delta = inBox.x * u_fxInterior[row].xyz * size.x + inBox.y * u_fxInterior[row + 1].xyz * size.y +
                     inBox.z * u_fxInterior[row + 2].xyz * size.z;
        float front = -dot(delta, Ng);
        weight *= smoothstep(-0.035 * cellSize, 0.10 * cellSize, front);
        if (weight <= 0.0)
            continue;
        weight *= ffProbeSight(grid, cell, delta + lift, Ng, front - min(0.06 * cellSize, 0.1), fade);
        if (weight <= 0.0)
            continue;
        vec3 bx = ffInteriorProbe(grid, cell, 1.0).rgb;
        vec3 by = ffInteriorProbe(grid, cell, 2.0).rgb;
        vec3 bz = ffInteriorProbe(grid, cell, 3.0).rgb;
        sumN += weight * max(dc.rgb + N.x * bx + N.y * by + N.z * bz, vec3_splat(0.0));
        sumR += weight * max(dc.rgb + R.x * bx + R.y * by + R.z * bz, vec3_splat(0.0));
        weights += weight;
    }
    lightN = sumN / max(weights, 0.1);
    lightR = sumR / max(weights, 0.1);
}

// The irradiance a uniformly bright polygon gives a unit normal N, over pi, from one of its edges a -> b (unit
// directions from the pixel): Lambert's polygon formula, the edge's angle times its plane's normal along N
// (Arvo, "Applications of Irradiance Tensors to the Simulation of Non-Lambertian Phenomena", SIGGRAPH 1995).
float ffEdgeIrradiance(vec3 a, vec3 b, vec3 N)
{
    vec3 normal = cross(a, b);
    float sine = length(normal);
    return atan2(sine, dot(a, b)) * dot(normal, N) / max(sine, 1e-7);
}

// The share of the hemisphere over the pixel (Pw, normal N) that window `i` takes up, cosine-weighted
// (fx::WindowFormFactor): the daylight it lets in. The window's quad is first cut to the part above the pixel's
// tangent plane (Sutherland-Hodgman against one plane: at most five corners), then summed edge by edge.
float ffInteriorWindow(int i, vec3 Pw, vec3 N)
{
    int row = int(u_fxInterior[0].z) + 4 * i;
    vec4 first = u_fxInterior[row];
    vec3 quad[4];
    quad[0] = first.xyz - Pw;
    quad[1] = u_fxInterior[row + 1].xyz - Pw;
    quad[2] = u_fxInterior[row + 2].xyz - Pw;
    quad[3] = u_fxInterior[row + 3].xyz - Pw;
    // From the window's middle: beyond its reach or behind its lit face the pixel gets nothing.
    vec3 fromMiddle = -0.25 * (quad[0] + quad[1] + quad[2] + quad[3]);
    float reach = length(fromMiddle);
    if (reach >= first.w || dot(fromMiddle, cross(quad[1] - quad[0], quad[2] - quad[0])) <= 0.0)
        return 0.0;
    vec3 kept[5];
    int count = 0;
    for (int k = 0; k < 4; ++k)
    {
        vec3 a = quad[k];
        vec3 b = quad[k == 3 ? 0 : k + 1];
        float ha = dot(a, N);
        float hb = dot(b, N);
        // A convex quad cut by a plane keeps at most five corners; a bent one is cut short rather than overrun.
        if (ha > 0.0 && count < 5)
            kept[count++] = normalize(a);
        if ((ha > 0.0) != (hb > 0.0) && count < 5)
            kept[count++] = normalize(a + (b - a) * (ha / (ha - hb)));
    }
    if (count < 3)
        return 0.0;
    float sum = 0.0;
    for (int k = 0; k < 5; ++k)
    {
        if (k >= count)
            break;
        sum += ffEdgeIrradiance(kept[k], kept[k + 1 == count ? 0 : k + 1], N);
    }
    return clamp(-sum / 6.2831853, 0.0, 1.0) * (1.0 - smoothstep(0.65 * first.w, first.w, reach));
}

// How much of window `i` is hidden from the pixel (Pw, normal N) by the room, 0..1: what the probes of the volumes over
// it (`cover`, ffInteriorVolumes) see of it, filtered a quarter of the smallest cell off the surface and divided by
// the filtered validity, mixed by the volumes' fades. 0 where no probe's sight is baked.
float ffWindowHidden(int i, vec3 Pw, vec3 N, vec4 cover)
{
    float window = u_fxInterior[int(u_fxInterior[0].z) + 4 * i + 1].w;
    float slab = floor(window * 0.25);
    vec4 channel = vec4(equal(vec4_splat(window - 4.0 * slab), vec4(0.0, 1.0, 2.0, 3.0)));
    float hidden = 0.0;
    float weights = 0.0;
    float most = 0.0;
    for (int v = 0; v < FF_INTERIOR_VOLUMES; ++v)
    {
        if (float(v) >= u_fxInterior[0].x)
            break;
        float w = cover[v];
        if (w <= 0.0 || window >= u_fxInterior[FF_INTERIOR_VOLUME(v) + 5].w)
            continue;
        int row = int(u_fxInterior[FF_INTERIOR_VOLUME(v) + 3].w);
        vec4 grid = u_fxInterior[row + 3];
        vec3 spacing = ffInteriorSize(row) / grid.xyz;
        vec3 off = Pw + N * (0.25 * min(min(spacing.x, spacing.y), spacing.z));
        vec3 cell = clamp(ffInteriorBox(row, off) * grid.xyz - 0.5, vec3_splat(0.0), grid.xyz - 1.0);
        float valid = ffInteriorProbe(grid, cell, 0.0).a;
        hidden += w * min(dot(ffInteriorProbe(grid, cell, 8.0 + slab), channel) / max(valid, 0.1), 1.0);
        weights += w;
        most = max(most, w);
    }
    return weights > 0.0 ? hidden / weights * most : 0.0;
}

// The daylight the place's windows give the pixel (world position Pw, shading normal N) under the volumes `cover`
// (ffInteriorVolumes), in the sky's colour with their tint, its brightest channel 1.
vec3 ffInteriorWindows(vec3 Pw, vec3 N, vec4 cover, vec3 tint)
{
    float sum = 0.0;
    for (int i = 0; i < FF_INTERIOR_WINDOWS; ++i)
    {
        if (float(i) >= u_fxInterior[0].y)
            break;
        float share = ffInteriorWindow(i, Pw, N);
        if (share > 0.0)
            sum += share * (1.0 - ffWindowHidden(i, Pw, N, cover));
    }
    vec3 colour = u_fxInterior[1].rgb * tint;
    return colour * (u_fxInterior[1].w * sum / max(max(colour.r, colour.g), max(colour.b, 1e-4)));
}

// What the lighting volumes make of the light at Pw: `cover` the fade of each, `response` their recolourings of the
// ambient mixed by their fades (rgb times the ambient's luminance, w times the ambient itself), `coverage` the
// strongest fade, `tint` the windows' tint. No change where no volume covers the point or the draw has no interior
// light.
void ffInteriorVolumes(vec3 Pw, out vec4 cover, out vec4 response, out float coverage, out vec3 tint)
{
    cover = vec4_splat(0.0);
    response = vec4_splat(0.0);
    coverage = 0.0;
    tint = vec3_splat(1.0);
    vec3 tints = vec3_splat(0.0);
    float weights = 0.0;
    for (int v = 0; v < FF_INTERIOR_VOLUMES; ++v)
    {
        if (float(v) >= u_fxInterior[0].x)
            break;
        float w = ffInteriorCoverage(v, Pw);
        cover[v] = w;
        response += w * u_fxInterior[FF_INTERIOR_VOLUME(v) + 4];
        tints += w * u_fxInterior[FF_INTERIOR_VOLUME(v) + 5].rgb;
        weights += w;
        coverage = max(coverage, w);
    }
    if (weights > 0.0)
    {
        response /= weights;
        tint = mix(tint, tints / weights, coverage);
    }
}

// The baked light of the volumes over Pw (ffInteriorBaked's arguments), mixed by their fades `cover`.
void ffInteriorProbes(vec3 Pw, vec3 Ng, vec3 N, vec3 R, vec4 cover, out vec3 lightN, out vec3 lightR)
{
    lightN = vec3_splat(0.0);
    lightR = vec3_splat(0.0);
    float weights = 0.0;
    float most = 0.0;
    for (int v = 0; v < FF_INTERIOR_VOLUMES; ++v)
    {
        if (float(v) >= u_fxInterior[0].x)
            break;
        float w = cover[v];
        int row = int(u_fxInterior[FF_INTERIOR_VOLUME(v) + 3].w);
        if (w <= 0.0 || row == 0)
            continue;
        vec3 n;
        vec3 r;
        ffInteriorBaked(row, Pw, Ng, N, R, n, r);
        lightN += w * n;
        lightR += w * r;
        weights += w;
        most = max(most, w);
    }
    lightN *= most / max(weights, 1e-5);
    lightR *= most / max(weights, 1e-5);
}

// The ambient irradiance `ambient` as the volumes leave it (ffInteriorVolumes), plus `baked`, the probes' light there
// already times their volume's fade.
vec3 ffInteriorAmbient(vec3 ambient, vec4 response, float coverage, vec3 baked)
{
    float luma = dot(ambient, vec3(0.2126, 0.7152, 0.0722));
    vec3 inside = ambient * response.w + luma * response.rgb;
    return mix(ambient, inside, coverage) + baked;
}
