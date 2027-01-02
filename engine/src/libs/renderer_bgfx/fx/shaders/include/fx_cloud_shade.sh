// The shadows of the fair-weather clouds drifting over the land and the sea (fx/cloud_shade.hpp): two octaves of value
// noise along the sun's rays, arithmetic alone (every texture unit of the lit programs is taken).
#ifndef FX_CLOUD_SHADE_SH
#define FX_CLOUD_SHADE_SH
#ifdef FX_FF_INTERIOR
#define fxCloudShade(p) 1.0
#else

// [0], [1] the rows from a point (view space; the sea: from the camera in world axes) to the noise's cells,
// [2] x: the share of the sun a cloud takes, 0: no clouds; y, z: the noise a cloud's edge begins and ends at
uniform vec4 u_fxClouds[3];

// The noise repeats after FX_CLOUD_PERIOD cells (fx::kCloudShadePeriod).
#define FX_CLOUD_PERIOD 289.0

vec4 fxCloudPermute(vec4 x)
{
    return mod((34.0 * x + vec4_splat(1.0)) * x, vec4_splat(FX_CLOUD_PERIOD));
}

float fxCloudNoise(vec2 p)
{
    vec2 cell = floor(p);
    vec2 f = p - cell;
    f = f * f * (vec2_splat(3.0) - 2.0 * f);
    cell = mod(cell, vec2_splat(FX_CLOUD_PERIOD));
    vec4 h = fxCloudPermute(fxCloudPermute(vec4(0.0, 1.0, 0.0, 1.0) + cell.xxxx) + vec4(0.0, 0.0, 1.0, 1.0) +
                            cell.yyyy);
    vec2 row = mix(h.xz, h.yw, f.x);
    return mix(row.x, row.y, f.y) * (1.0 / FX_CLOUD_PERIOD);
}

// The share of the sun's light the clouds let through to `p`.
float fxCloudShade(vec3 p)
{
    if (u_fxClouds[2].x <= 0.0)
        return 1.0;
    vec2 at = vec2(dot(u_fxClouds[0], vec4(p, 1.0)), dot(u_fxClouds[1], vec4(p, 1.0)));
    // The finer octave's lattice is turned against the first one's by whole cells, so it repeats with it.
    float cover = 0.68 * fxCloudNoise(at) + 0.32 * fxCloudNoise(vec2(2.0 * at.x + at.y, 2.0 * at.y - at.x));
    return 1.0 - u_fxClouds[2].x * smoothstep(u_fxClouds[2].y, u_fxClouds[2].z, cover);
}

#endif
#endif
