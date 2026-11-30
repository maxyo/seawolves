// Caustics on what lies under a place's water (a game's fft_caustics_*, as Caribbean Legend draws them; FX_FF_CAUSTICS: the
// pbr families without the AO volume, whose unit 12 this takes: src/effects/lighting.cpp bind_unit12).
// u_fxCaustics: [0] x strength, y 1 / the pattern's size (metres), z the clock times the speed, w the depth (metres) at
// which they are half as strong; [1] x the water's still level (world y), y the pattern's cutoff, z its softness (0: a
// step), w 1 = on (else no fetch).
#ifdef FX_FF_CAUSTICS
SAMPLER2D(s_fxCaustics, 12);
uniform vec4 u_fxCaustics[2];
// The light focused on the point Pw (world, normal Nw, towards the sun Lw) by the water above it: the pattern where the
// sun's ray refracted through a flat surface meets the water, twice at two scales and drifts, faded with the depth.
float ffCaustics(vec3 Pw, vec3 Nw, vec3 Lw, vec3 eye)
{
    if (u_fxCaustics[1].w < 0.5)
        return 0.0;
    float depth = u_fxCaustics[1].x - Pw.y;
    if (depth <= 0.0)
        return 0.0;
    float fade = smoothstep(0.0, 0.2, depth) * exp2(-depth / u_fxCaustics[0].w);
    vec3 refracted = -refract(-Lw, vec3(0.0, 1.0, 0.0), 0.75);
    float facing = mix(0.25, 1.0, abs(dot(Nw, refracted))) * smoothstep(0.0, 0.15, Lw.y);
    if (fade * facing <= 0.0001)
        return 0.0;
    float motion = u_fxCaustics[0].z;
    vec2 uv = (Pw.xz + refracted.xz * depth / max(refracted.y, 0.1)) * u_fxCaustics[0].y;
    vec2 distortion = sin(uv.yx * 2.7 + vec2(motion, -motion * 0.7)) * 0.07;
    // The pattern's level by the distance (a cell of 1/120 of the distance), as the game's engine picks it.
    float lod = max(log2(max(distance(eye, Pw) * u_fxCaustics[0].y / 120.0, 1.0)), 0.0);
    float first = texture2DLod(s_fxCaustics, uv + distortion + vec2(0.12, 0.08) * motion, lod).r;
    vec2 turned = vec2(0.8 * uv.x - 0.6 * uv.y, 0.6 * uv.x + 0.8 * uv.y) * 1.13;
    float second = texture2DLod(s_fxCaustics, turned - distortion + vec2(-0.09, 0.11) * motion, lod).r;
    float value = first * mix(0.6, 1.0, second);
    float pattern = u_fxCaustics[1].z > 0.0 ? smoothstep(0.0, u_fxCaustics[1].z, value - u_fxCaustics[1].y)
                                            : step(u_fxCaustics[1].y, value);
    return pattern * u_fxCaustics[0].x * fade * facing;
}
#endif
