// Integer hash and value noise of the sea's shaders (sea_surface.sh, fs_port_sea2.sc, fs_port_wdmsea.sc). On integers
// every GPU gives the same pattern; a float hash loses its low bits differently from driver to driver.
#ifndef SEA_NOISE_SH
#define SEA_NOISE_SH

// Two 24-bit values for an integer cell: its coordinates folded with two odd multipliers, then the lowbias32 integer
// mix (Wellons, "Prospecting for Hash Functions", 2018) on two lanes. sea_gpu::warp_hash is the CPU's copy.
uvec2 seaCellBits(vec2 cell)
{
    uvec2 c = uvec2(ivec2(cell));
    uint seed = (c.x * 1597334677u) ^ (c.y * 3812015801u);
    uvec2 v = uvec2(seed, seed ^ 0x9e3779b9u);
    v ^= v >> 16u;
    v *= 0x7feb352du;
    v ^= v >> 15u;
    v *= 0x846ca68bu;
    v ^= v >> 16u;
    return v >> 8u;
}

// Two independent values in [0, 1] for an integer cell.
vec2 seaCellHash(vec2 cell)
{
    return vec2(seaCellBits(cell)) * (1.0 / 16777215.0);
}

// Two channels of value noise in [0, 1]: the hashes of the four corners of the cell around `p`, blended by Perlin's
// quintic fade (Perlin, "Improving Noise", 2002) so the noise has no visible cell edges.
vec2 seaValueNoise2(vec2 p)
{
    vec2 cell = floor(p);
    vec2 t = p - cell;
    vec2 fade = t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
    vec2 bottom = mix(seaCellHash(cell), seaCellHash(cell + vec2(1.0, 0.0)), fade.x);
    vec2 top = mix(seaCellHash(cell + vec2(0.0, 1.0)), seaCellHash(cell + vec2(1.0, 1.0)), fade.x);
    return mix(bottom, top, fade.y);
}

float seaValueNoise(vec2 p)
{
    return seaValueNoise2(p).x;
}

#endif
