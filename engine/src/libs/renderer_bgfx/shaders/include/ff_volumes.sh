
// How open to the sky the pixel's place is (src/effects/visibility.hpp, fx/visibility.hpp; stage 5 =
// fx::kVisibilityStage, the stage 0 cube map's unit, which no lit or baked variant has): x sky (cosine-weighted, to the
// place's bounds), y open (the share of directions more than 15° up that reach out). P and the geometric normal Ng in
// view space: the volume is read off the surface along Ng, on the side the surface faces (a wall's own cells would
// mix in the other side's). u_fxVisibility: view space -> volume uvw; u_fxVisibilityParams: x the volume's share
// while it fades in after it arrived (lighting.cpp kVolumeFade; open sky for the rest; 0: no volume, everything counts
// as under open sky), y that offset in metres. A texture with the occlusion lobes is slabs along y, the visibility
// lowest (src/effects/visibility.hpp): z is the height of a slab, w the highest coordinate that reads the lowest one
// alone; each read is kept half a texel inside its slab, as a texture of its own clamps.
// Read once per pixel: every term that needs it takes the value.
// A stage 0 cube map takes the unit: such a draw has no lit or baked variant, and its place counts as open.
#ifndef STAGE0_CUBE
SAMPLER3D(s_fxVisibility, 5);
uniform mat4 u_fxVisibility;
uniform vec4 u_fxVisibilityParams;
#endif
vec2 ffVisibility(vec3 P, vec3 Ng)
{
#ifdef STAGE0_CUBE
    return vec2(1.0, 1.0);
#else
    if (u_fxVisibilityParams.x <= 0.0)
        return vec2(1.0, 1.0);
    vec3 uvw = mul(u_fxVisibility, vec4(P + Ng * u_fxVisibilityParams.y, 1.0)).xyz;
    uvw.y = min(uvw.y, u_fxVisibilityParams.w);
    vec2 seen = texture3D(s_fxVisibility, uvw).xy;
    return mix(vec2(1.0, 1.0), seen, u_fxVisibilityParams.x);
#endif
}
// Whether the sun can reach the pixel at all, from the volume's openness: closed under a roof (an interior, an
// arcade), open as soon as a share of the sky above 15° is. It gates the sun; it does not dim it: where the sun
// comes through, its shadow map alone says how much (the two multiplied darkened a sunlit alley twice).
float ffSunReach(float open)
{
    return smoothstep(0.0, 0.2, open);
}
// The ambient-occlusion lobes of the place's probes (fx/ao_volume.hpp): the second slab of the probes' texture at
// stage 5 (above), on the visibility's grid and transform. u_fxAoParams: x strength (0 = no occlusion for this draw;
// times fx_ao_gain), y contrast, z normal offset in metres (one cell: every cell the filter mixes lies before the
// surface), w 1 / what an open surface sees. The four cosine lobes are fx::AoLobeAxes (RGBA).
#if defined(FX_FF_AO) && !defined(STAGE0_CUBE)
uniform vec4 u_fxAoParams;
// The lobes' weights for the world-space normal Nw, computed once: a baked pixel reads the volume at three places
// with the same normal.
vec4 ffAoLobes(vec3 Nw)
{
    const float k = 0.57735027;
    return max(vec4(dot(Nw, vec3(k, k, k)), dot(Nw, vec3(k, -k, -k)), dot(Nw, vec3(-k, k, -k)), dot(Nw, vec3(-k, -k, k))), 0.0);
}
// The occlusion at P off the surface along Ng, for a draw with the volume (u_fxAoParams.x > 0); w: ffAoLobes, wSum:
// max(their sum, 1e-4).
float ffAoVolume(vec3 P, vec3 Ng, vec4 w, float wSum)
{
    vec3 uvw = mul(u_fxVisibility, vec4(P + Ng * u_fxAoParams.z, 1.0)).xyz;
    float slab = u_fxVisibilityParams.z, top = u_fxVisibilityParams.w;
    uvw.y = clamp(uvw.y, slab - top, top) + slab;
    vec4 lobes = texture3D(s_fxVisibility, uvw);
    float seen = dot(lobes, w) / wSum;
    float ao = clamp(seen * u_fxAoParams.w, 0.0, 1.0);
    return max(mix(1.0, pow(ao, u_fxAoParams.y), u_fxAoParams.x), 0.0); // (the strength may pass 1: fx_ao_gain)
}
// The contact occlusion (fx/contact_occlusion.hpp): what the still things standing together leave of every light at
// P, in linear light. Most cells have no brick: one fetch says so. u_fxContact: x steps across a brick, y one step
// in metres (the offset along Ng), z half of what a surface's own plane takes of a lobe, w the power of the visible
// share (0: this draw takes none). u_fxProbes: xyz the probes' texture in texels, w the rows of one slab. It is of
// the outdoors: the interior programs, at their limit of uniforms, do not have it.
#ifdef FX_FF_INTERIOR
float ffContact(vec3 P, vec3 Ng, vec4 w, float wSum)
{
    return 1.0;
}
#else
uniform vec4 u_fxContact;
uniform vec4 u_fxProbes;
float ffContact(vec3 P, vec3 Ng, vec4 w, float wSum)
{
    if (u_fxContact.w <= 0.0)
        return 1.0;
    vec3 at = mul(u_fxVisibility, vec4(P + Ng * u_fxContact.y, 1.0)).xyz * u_fxProbes.xyz;
    vec3 cell = floor(at);
    if (any(lessThan(cell, vec3_splat(0.0))) || any(greaterThanEqual(cell, u_fxProbes.xwz)))
        return 1.0;
    vec2 number = floor(texelFetch(s_fxVisibility, ivec3(cell), 0).zw * 255.0 + vec2_splat(0.5));
    float brick = number.x + 256.0 * number.y - 1.0;
    if (brick < 0.0)
        return 1.0;
    // The brick's place: along x, then z, then up (half a brick added: a quotient just under a whole one stays there).
    float edge = u_fxContact.x + 1.0;
    float across = floor(u_fxProbes.x / edge + 0.01);
    float deep = floor(u_fxProbes.z / edge + 0.01);
    float row = floor((brick + 0.5) / across);
    float layer = floor((row + 0.5) / deep);
    vec3 first = vec3(brick - row * across, layer, row - layer * deep) * edge + vec3(0.5, 2.0 * u_fxProbes.w + 0.5, 0.5);
    vec4 lobes = texture3DLod(s_fxVisibility, (first + (at - cell) * u_fxContact.x) / u_fxProbes.xyz, 0.0);
    float open = 1.0 - u_fxContact.z * (1.0 - dot(w, w) / wSum);
    return pow(clamp(dot(lobes, w) / (wSum * open), 0.0, 1.0), u_fxContact.w);
}
#endif
#endif
