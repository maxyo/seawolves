// A game's interior light (the INTERIOR block of the interior families; src/effects/lamp_shadows.hpp, "the interior
// light"): its lighting volume recolours the ambient inside it and adds the light baked into its probes, as Caribbean
// Legend's lighting pass does. The probes are the room light at unit 8 (s_fxRoomLight of ff_lamps.sh): four slabs
// along z, the irradiance's dc and its first band along world x, y and z, each times the probe's validity, which the
// first slab's alpha holds (fx::BuildInteriorLight). All in absolute world space.
// u_fxInterior[0..2]: the rows of the turn from the world into the volume's box, 0..1 over its size (w the offset)
// u_fxInterior[3]: xyz the box's size over its fade distance, w 1 = this draw has the interior light, else 0
// u_fxInterior[4]: the ambient inside: rgb times the ambient's luminance, w times the ambient itself
// u_fxInterior[5]: xyz the probes along the box's axes, w the sample's lift off the surface along its normal (metres)
uniform vec4 u_fxInterior[6];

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
