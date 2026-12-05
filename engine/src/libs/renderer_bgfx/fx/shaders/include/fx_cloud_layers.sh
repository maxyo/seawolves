// The sky's cloud layers' geometry shared by the drawn sky (fs_fx_sky.sc) and the shafts' source
// (fs_fx_shaft_mask.sc, which needs where each layer stands along a direction to know how much light it lets through):
// the cells' hash, a layer's turn and drift, the rain clouds' reveal.
#ifndef FX_CLOUD_LAYERS_SH
#define FX_CLOUD_LAYERS_SH

// Three pseudo-random numbers of a cell, from arithmetic only (no sine: its precision differs between GPUs).
vec3 fxCellHash(vec3 p)
{
    p = fract(p * vec3(0.1031, 0.11369, 0.13787));
    p += dot(p, p.yzx + 19.19);
    return fract(vec3((p.x + p.y) * p.z, (p.x + p.z) * p.y, (p.y + p.z) * p.x));
}

// A direction turned about the vertical by a layer's turn (cosine, sine).
vec3 fxTurnLayer(vec3 d, vec2 turn)
{
    return vec3(turn.x * d.x - turn.y * d.z, d.y, turn.y * d.x + turn.x * d.z);
}

// A layer's direction `d` (turned) moved by its drift `shift` over its plane (the drift over the layer's height): the
// point the layer's plane meets along `d` moved back by the drift; nearer the horizon the same drift is a smaller turn.
vec3 fxDrift(vec3 d, vec2 shift)
{
    // A game's own layers do not drift: their direction as it is.
    if (shift.x == 0.0 && shift.y == 0.0)
        return d;
    return normalize(d - vec3(shift.x, 0.0, shift.y) * max(d.y, 0.0));
}

// The rain clouds' reveal: three octaves of value noise over the direction, past a threshold that falls as their
// cover grows.
float fxValueNoise(vec3 p)
{
    vec3 cell = floor(p);
    vec3 f = p - cell;
    f = f * f * (3.0 - 2.0 * f);
    float a = mix(fxCellHash(cell).x, fxCellHash(cell + vec3(1.0, 0.0, 0.0)).x, f.x);
    float b = mix(fxCellHash(cell + vec3(0.0, 1.0, 0.0)).x, fxCellHash(cell + vec3(1.0, 1.0, 0.0)).x, f.x);
    float c = mix(fxCellHash(cell + vec3(0.0, 0.0, 1.0)).x, fxCellHash(cell + vec3(1.0, 0.0, 1.0)).x, f.x);
    float d = mix(fxCellHash(cell + vec3(0.0, 1.0, 1.0)).x, fxCellHash(cell + vec3(1.0, 1.0, 1.0)).x, f.x);
    return mix(mix(a, b, f.y), mix(c, d, f.y), f.z);
}

float fxRainReveal(vec3 dir, float cover)
{
    if (cover <= 0.0)
        return 0.0;
    if (cover >= 1.0)
        return 1.0;
    vec3 p = normalize(dir) * 5.0 + vec3(17.3, 9.2, -4.7);
    float n = fxValueNoise(p) * 0.65 + fxValueNoise(p * 2.03 + vec3(3.1, -7.2, 5.4)) * 0.25 +
              fxValueNoise(p * 4.11 + vec3(-8.4, 2.7, 11.6)) * 0.10;
    float feather = 0.055;
    float threshold = mix(1.0 + feather, -feather, cover);
    return smoothstep(threshold - feather, threshold + feather, n);
}

#endif // FX_CLOUD_LAYERS_SH
