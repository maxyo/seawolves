// A game's interior light (the INTERIOR block of the interior families; src/effects/lamp_shadows.hpp, "the interior
// light"): its lighting volume recolours the ambient inside it and adds the light baked into its probes, and its
// windows add the daylight (a game lit by its hours lights its interiors so). The probes are the room light at unit 8
// (s_fxRoomLight of ff_lamps.sh): four slabs along z, the irradiance's dc and its first band along world x, y and z,
// each times the probe's validity, which the first slab's alpha holds (fx::BuildInteriorLight). All in absolute world
// space.
// u_fxInterior[0..2]: the rows of the turn from the world into the volume's box, 0..1 over its size (w the offset)
// u_fxInterior[3]: xyz the box's size over its fade distance, w 1 = this draw has the interior light, else 0
// u_fxInterior[4]: the ambient inside: rgb times the ambient's luminance, w times the ambient itself
// u_fxInterior[5]: xyz the probes along the box's axes, w the sample's lift off the surface along its normal (metres)
// u_fxInterior[6]: rgb the light of the place's windows (fx::PackInteriorWindows), w how many follow
// u_fxInterior[7 + 4i ..]: window i's corners in order, the first one's w the distance from its middle where its
//                  light ends
#define FF_INTERIOR_WINDOWS 8
uniform vec4 u_fxInterior[39];

vec3 ffInteriorBox(vec3 Pw)
{
    vec4 p = vec4(Pw, 1.0);
    return vec3(dot(u_fxInterior[0], p), dot(u_fxInterior[1], p), dot(u_fxInterior[2], p));
}

// 0 outside the box .. 1 its fade distance inside its faces and further (smoothstep).
float ffInteriorCoverage(vec3 box)
{
    if (any(lessThan(box, vec3_splat(0.0))) || any(greaterThan(box, vec3_splat(1.0))))
        return 0.0;
    vec3 depth = (0.5 - abs(box - 0.5)) * u_fxInterior[3].xyz;
    return smoothstep(0.0, 1.0, min(min(depth.x, depth.y), depth.z));
}

// The baked light at Pw for the shading normal N, taken off the surface along its geometric normal Ng (world): the
// valid probes around it weighted trilinearly, a cell with few valid probes faded rather than amplified.
vec3 ffInteriorBaked(vec3 Pw, vec3 Ng, vec3 N)
{
    vec3 dims = u_fxInterior[5].xyz;
    vec3 box = ffInteriorBox(Pw + Ng * u_fxInterior[5].w);
    vec3 cell = clamp(box * dims - 0.5, vec3_splat(0.0), dims - 1.0);
    vec2 xy = (cell.xy + 0.5) / dims.xy;
    float z = (cell.z + 0.5) / (4.0 * dims.z);
    float slab = 0.25;
    vec4 dc = texture3D(s_fxRoomLight, vec3(xy, z));
    vec3 e = dc.rgb + N.x * texture3D(s_fxRoomLight, vec3(xy, z + slab)).rgb +
             N.y * texture3D(s_fxRoomLight, vec3(xy, z + 2.0 * slab)).rgb +
             N.z * texture3D(s_fxRoomLight, vec3(xy, z + 3.0 * slab)).rgb;
    return max(e, vec3_splat(0.0)) / max(dc.a, 0.1);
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
    vec4 first = u_fxInterior[7 + 4 * i];
    vec3 quad[4];
    quad[0] = first.xyz - Pw;
    quad[1] = u_fxInterior[8 + 4 * i].xyz - Pw;
    quad[2] = u_fxInterior[9 + 4 * i].xyz - Pw;
    quad[3] = u_fxInterior[10 + 4 * i].xyz - Pw;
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

// The daylight the place's windows give the pixel (world position Pw, shading normal N).
vec3 ffInteriorWindows(vec3 Pw, vec3 N)
{
    float sum = 0.0;
    for (int i = 0; i < FF_INTERIOR_WINDOWS; ++i)
    {
        if (float(i) >= u_fxInterior[6].w)
            break;
        sum += ffInteriorWindow(i, Pw, N);
    }
    return u_fxInterior[6].rgb * sum;
}

// The ambient irradiance `ambient` at Pw as the interior light leaves it.
vec3 ffInteriorAmbient(vec3 ambient, vec3 Pw, vec3 Ng, vec3 N)
{
    if (u_fxInterior[3].w < 0.5)
        return ambient;
    float coverage = ffInteriorCoverage(ffInteriorBox(Pw));
    if (coverage <= 0.0)
        return ambient;
    float luma = dot(ambient, vec3(0.2126, 0.7152, 0.0722));
    vec3 inside = ambient * u_fxInterior[4].w + luma * u_fxInterior[4].rgb;
    return mix(ambient, inside, coverage) + ffInteriorBaked(Pw, Ng, N) * coverage;
}
