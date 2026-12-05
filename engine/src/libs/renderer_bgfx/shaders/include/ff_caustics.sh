// Caustics on what lies under a place's water (a game's fft_caustics_* pattern; FX_FF_CAUSTICS: the
// lit, baked and pbr families without the AO volume, whose unit 12 this takes: src/effects/lighting.cpp bind_unit12).
// u_fxCaustics: [0] x strength, y 1 / the pattern's size (metres), z the clock times the speed, w the depth (metres) at
// which they are half as strong; [1] x the water's still level (world y), y the pattern's cutoff, z its softness (0: a
// step), w the depth (metres) below the still level over which they grow from none at the waterline (0: off, no
// fetch).
#ifdef FX_FF_CAUSTICS
SAMPLER2D(s_fxCaustics, 12);
uniform vec4 u_fxCaustics[2];

// The pattern at the water-plane coordinate `at` (in the pattern's repeats) and the clock `t`: two copies of the
// texture, the second turned by 37 degrees and 1.17 times smaller, drifting apart over a slow sine warp; where both
// are bright the light is strongest.
float ffCausticsPattern(vec2 at, float t, float lod)
{
    vec2 warp = 0.06 * vec2(sin(2.3 * at.y + 0.9 * t), sin(2.9 * at.x - 0.6 * t));
    vec2 turned = 1.17 * vec2(0.7986 * at.x - 0.6018 * at.y, 0.6018 * at.x + 0.7986 * at.y);
    float near = texture2DLod(s_fxCaustics, at + warp + t * vec2(0.10, 0.07), lod).r;
    float far = texture2DLod(s_fxCaustics, turned - warp + t * vec2(-0.08, 0.12), lod).r;
    return near * (0.6 + 0.4 * far);
}

// The sunlight the water above focuses on the point Pw (world, normal Nw; Lw towards the sun, eye the camera): the
// sun's ray refracted into the water (index 1.33) meets the still surface over the point at the pattern, which is
// cut and softened, growing from none at the waterline over u_fxCaustics[1].w, weaker the deeper the point (half at
// u_fxCaustics[0].w) and the more the ray grazes the surface.
float ffCaustics(vec3 Pw, vec3 Nw, vec3 Lw, vec3 eye)
{
    if (u_fxCaustics[1].w <= 0.0)
        return 0.0;
    float below = u_fxCaustics[1].x - Pw.y;
    if (below <= 0.0)
        return 0.0;
    vec3 ray = refract(-Lw, vec3(0.0, 1.0, 0.0), 0.75);
    float strength = u_fxCaustics[0].x * smoothstep(0.0, u_fxCaustics[1].w, below) * exp(-0.6931472 * below / u_fxCaustics[0].w) *
                     mix(0.25, 1.0, abs(dot(Nw, ray))) * smoothstep(0.0, 0.15, Lw.y);
    if (strength <= 0.0001 * u_fxCaustics[0].x)
        return 0.0;
    // Back up the refracted ray to the surface.
    vec2 surface = Pw.xz - ray.xz * below / max(-ray.y, 0.1);
    float scale = u_fxCaustics[0].y;
    // A mip level whose texel covers about 1/120 of the distance.
    float lod = max(log2(max(distance(eye, Pw) * scale, 1.0)) - 6.9069, 0.0);
    float light = ffCausticsPattern(surface * scale, u_fxCaustics[0].z, lod);
    float edge = u_fxCaustics[1].z;
    float cut = edge > 0.0 ? smoothstep(0.0, edge, light - u_fxCaustics[1].y) : step(u_fxCaustics[1].y, light);
    return cut * strength;
}
#endif
