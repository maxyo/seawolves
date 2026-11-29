$input v_color0, v_color1, v_texcoord0, v_texcoord1, v_texcoord2, v_texcoord3, v_texcoord4, v_fog
// The world map's own sea model (Caribbean Legend's "wdm_material"; technique WdmMapSea, vs_port_wdmsea), lit forward
// as that game's deferred pass lights it, with its numbers:
// - colour: the hour's deep and shallow colours mixed by the mask's depth (R), drawn 70 % of the way from the deep;
// - surf foam: fronts that run from the open sea to the shore across the mask's surf band (G), a new one 0.95 times a
//   second, each broken into segments by value noise and the game's foam noise map;
// - relief: the medium and small normal maps scrolled over the first texture coordinates, two swells on the world
//   plane (phase noise, breakup, a warp) with the swell's parallax traced along the view, ridged turbulent waves; all
//   scaled by the mask's wave activity (B) and calmed in the surf;
// - light: Lambert under the sun as surfaces take it and the fill; the sun's GGX highlight (F0 0.04) at the engine's
//   roughness, a little rougher where the waves are calm, and the engine's Phong glint of the sun's reflection times the
//   preset's ambient; times the exposure. (Its reflections of the sky and the ships are not drawn.)
// The large normal map has no strength in that game, and its cloud textures are not read by its sea: neither is bound.
#define FF_SCENE_ENCODED 1 // the light is written in the picture's encoding below
#include "port_ps.sh"
#include "fx_scene_out.sh"
SAMPLER2D(s_tex0, 0); // the ocean mask (second texture coordinates): R depth, G surf, B wave activity
SAMPLER2D(s_tex1, 1); // the medium normal map
SAMPLER2D(s_tex2, 2); // the small normal map
SAMPLER2D(s_tex3, 3); // the foam noise map
// u_psc (WdmMapSea::LRender): [0] rgb the deep colour, w the clock (seconds); [1] rgb the shallow colour, w the foam's
// strength; [2] xyz towards the sun (world); [3] rgb the sun's light on surfaces; [4] rgb the fill; [5] xyz the eye;
// [6] rgb the preset's ambient (colour times intensity), w the roughness; [7] x the glint's Phong power, y the quality
// preset (0 «Низкая», 1 «Средняя», 2 «Высокая»), z the parallax trace's most steps.

#define WDM_ACTIVITY_MIN 0.1
#define WDM_DEPTH_COLOR 0.7
#define WDM_SURF_START 0.5
#define WDM_SURF_END 0.92
#define WDM_FOAM_ALPHA 0.8
#define WDM_PI 3.14159265

float wdmHash(vec2 p)
{
    vec3 q = fract(vec3(p.x, p.y, p.x) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

float wdmNoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = wdmHash(i), b = wdmHash(i + vec2(1.0, 0.0));
    float c = wdmHash(i + vec2(0.0, 1.0)), d = wdmHash(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

// Four octaves, halving; each octave's coordinates scaled and shifted.
float wdmFbm(vec2 p)
{
    float v = 0.5 * wdmNoise(p);
    p = p * 2.03 + vec2(17.3, 41.7);
    v += 0.25 * wdmNoise(p);
    p = p * 2.01 + vec2(73.1, 19.4);
    v += 0.125 * wdmNoise(p);
    p = p * 2.07 + vec2(29.8, 61.2);
    v += 0.0625 * wdmNoise(p);
    return clamp(v, 0.0, 1.0);
}

// Two octaves, two thirds and one third.
float wdmFbm2(vec2 p)
{
    float v = 0.6667 * wdmNoise(p);
    v += 0.3333 * wdmNoise(p * 2.03 + vec2(17.3, 41.7));
    return clamp(v, 0.0, 1.0);
}

vec3 wdmStrength(vec3 n, float strength)
{
    return normalize(vec3(n.xy * strength, n.z));
}

vec3 wdmBlend(vec3 a, vec3 b)
{
    return normalize(vec3(a.xy + b.xy, 1.0));
}

// One swell's phase and amplitude at `p` (the warped world plane): its phase wanders with noise and its crests break up
// along their length.
vec2 wdmSwell(vec2 p, vec2 dir, float amp, float freq, float speed, float t, float seed, float breakupWeight)
{
    vec2 d = normalize(dir);
    vec2 side = vec2(-d.y, d.x);
    float wander =
        (wdmFbm(p * 0.055 + vec2(t * 0.18 * 0.27, -t * 0.18 * 0.16) + vec2(seed * 4.13, seed * 1.71)) * 2.0 - 1.0) *
        1.25;
    vec2 cut = vec2(dot(p, side) * 0.075, dot(p, d) * 0.075 * 0.35) + vec2(t * 0.12 * 0.31, -t * 0.12 * 0.19) +
               vec2(seed, seed * 2.37);
    float breakup = mix(1.0, smoothstep(0.45, 0.95, wdmFbm(cut)), 0.45);
    return vec2(dot(p, d) * freq + t * speed + wander, amp * mix(1.0, breakup, breakupWeight));
}

// Where the view ray, going down from the crests' height, first meets the two swells: the height of that point.
float wdmTraceSwell(vec2 phase, vec2 amplitude, vec2 phasePerHeight, float maxSteps)
{
    float peak = amplitude.x + amplitude.y;
    if (peak <= 0.0)
        return 0.0;
    float travel = 2.0 * peak * max(abs(phasePerHeight.x), abs(phasePerHeight.y));
    int steps = int(clamp(ceil(travel * 2.0), 3.0, maxSteps));
    float lastY = peak;
    float lastGap = peak - dot(amplitude, sin(phase + peak * phasePerHeight));
    for (int i = 1; i <= 16; ++i)
    {
        if (i > steps)
            break;
        float y = mix(peak, -peak, float(i) / float(steps));
        float gap = y - dot(amplitude, sin(phase + y * phasePerHeight));
        if (gap <= 0.0)
            return mix(lastY, y, lastGap / max(lastGap - gap, 1e-6));
        lastY = y;
        lastGap = gap;
    }
    return -peak;
}

// The swells' slope, their crests sharpened by a third of a squared cosine.
vec3 wdmSwellNormal(vec2 phase, vec2 amplitude, vec2 dir1, vec2 dir2, vec2 freq)
{
    vec2 c = cos(phase);
    vec2 shaped = mix(c, sign(c) * c * c, 0.35);
    vec2 slope = normalize(dir1) * (shaped.x * amplitude.x * freq.x) + normalize(dir2) * (shaped.y * amplitude.y * freq.y);
    return normalize(vec3(-slope, 1.0));
}

// One ridged layer of the turbulent waves: stretched along its direction, two drifting copies that pulse into each
// other.
float wdmTurbulentLayer(vec2 p, vec2 dir, float speed, float morph, float scale, float t, vec2 seed)
{
    vec2 d = normalize(dir);
    vec2 s = vec2(-d.y, d.x);
    vec2 q = vec2(dot(p * scale, d) * 1.45, dot(p * scale, s) * 0.72);
    vec2 q1 = q + d * t * speed + vec2(t * speed * 0.37, -t * speed * 0.21) + seed;
    vec2 q2 = q * 1.31 - d * t * speed * 0.55 + vec2(-t * speed * 0.25, t * speed * 0.39) + seed * 1.71 +
              vec2(19.7, 43.2);
    float r1 = 1.0 - abs(wdmFbm2(q1) * 2.0 - 1.0);
    float r2 = 1.0 - abs(wdmFbm2(q2) * 2.0 - 1.0);
    float pulse = 0.5 + 0.5 * sin(t * morph + dot(seed, vec2(0.37, 0.61)));
    return pow(clamp(mix(r1, r2, pulse), 0.0, 1.0), 2.15);
}

float wdmTurbulentHeight(vec2 xz, float t)
{
    vec2 da = normalize(vec2(0.85, 0.22)), db = normalize(vec2(0.75, 0.32)), dc = normalize(vec2(0.95, -0.10));
    vec2 wa = xz * 0.00875 + da * t * 0.18;
    vec2 wb = xz * 0.01775 - db * t * 0.13;
    vec2 warp = vec2(wdmFbm2(wa + vec2(13.7, 91.2)) - wdmFbm2(wb + vec2(77.4, 28.6)),
                     wdmFbm2(wa * 1.31 + vec2(51.3, 19.7)) - wdmFbm2(wb * 1.17 + vec2(22.8, 63.5)));
    vec2 p = xz * 0.06 + warp * 9.0 * 0.06;
    float h = 0.60 * wdmTurbulentLayer(p, da, 0.52, 1.35, 1.00, t, vec2(11.3, 47.9)) +
              0.28 * wdmTurbulentLayer(p, db, 0.37, 1.05, 1.85, t, vec2(73.2, 19.4)) +
              0.04 * wdmTurbulentLayer(p, dc, 0.31, 0.85, 3.40, t, vec2(31.8, 92.6));
    vec2 drift = vec2(wdmFbm2(xz * 0.00475 + vec2(t * 0.041, -t * 0.026)),
                      wdmFbm2(xz * 0.00575 + vec2(-t * 0.033, t * 0.052)));
    float activity = wdmFbm2(xz * 0.008 + da * t * 0.12 + drift * 0.45 + vec2(43.1, 17.8));
    return clamp(h * mix(1.0, activity, 0.38) * 0.7, 0.0, 1.0);
}

// One shore front at `front` (0 the open sea's edge of the surf band, 1 the shore): a sharp face, a fading tail.
float wdmFront(float coord, float front)
{
    float d = front - coord;
    float tail = 1.0 - smoothstep(0.030, 0.030 + 0.240, d);
    return smoothstep(-0.010, 0.0, d) * pow(clamp(tail, 0.0, 1.0), 1.25);
}

// The segments a front of cycle `cycle` is broken into: three value noises over the mask, softened by the foam noise.
float wdmSegments(vec2 uv, float cycle)
{
    float a = wdmNoise(uv * 180.0 + vec2(cycle * 19.17, cycle * 7.31));
    float b = wdmNoise(uv * 260.0 + vec2(cycle * 5.73 + 17.31, cycle * 23.41 + 43.77));
    float c = wdmNoise(uv * 360.0 + vec2(cycle * 31.13 + 71.19, cycle * 3.91 + 11.43));
    float segment = smoothstep(0.58, 0.80, max(max(a, b), c));
    float soft = smoothstep(0.52, 0.94, texture2D(s_tex3, uv * 16.0 + vec2(cycle * 0.173, cycle * 0.317)).r);
    return clamp(mix(segment, segment * soft, 0.85), 0.0, 1.0);
}

float wdmCycleFoam(vec2 uv, float coord, float t, float cycle)
{
    float front = (t - cycle / 0.95) * 0.68;
    if (front < -0.1 || front > 1.0 + 0.030 + 0.240)
        return 0.0;
    return wdmFront(coord, front) * wdmSegments(uv, cycle);
}

float wdmSurfFoam(float surf, vec2 uv, float t, float strength)
{
    float cycle = floor(t * 0.95);
    float distort = texture2D(s_tex3, uv * 3.0 * 1.73 + vec2(cycle * 5.11, cycle * 9.37)).r;
    float coord = clamp((surf + (distort - 0.5) * 0.003 - WDM_SURF_START) / (WDM_SURF_END - WDM_SURF_START), 0.0, 1.0);
    float wave = clamp(max(wdmCycleFoam(uv, coord, t, cycle), 0.75 * wdmCycleFoam(uv, coord, t, cycle - 1.0)), 0.0, 1.0);
    float zone = smoothstep(WDM_SURF_START, WDM_SURF_START + 0.08, surf) *
                 (1.0 - smoothstep(WDM_SURF_END - 0.06, WDM_SURF_END, surf));
    return clamp(wave * zone * smoothstep(0.08, 0.36, coord) * strength, 0.0, 1.0);
}

void main()
{
    vec2 uv = v_texcoord0.xy;
    vec2 maskUv = v_texcoord0.zw;
    vec3 world = v_texcoord1.xyz;
    float t = u_psc[0].w;

    vec4 mask = texture2D(s_tex0, maskUv);
    float activity = mix(WDM_ACTIVITY_MIN, 1.0, clamp(mask.b, 0.0, 1.0));
    float surfZone = smoothstep(WDM_SURF_START, WDM_SURF_END, mask.g);

    // The quality preset's share of the relief (u_psc[7].y): «Низкая» only the mask's colour, the foam and the scrolled
    // normal maps; «Средняя» also the varying strength and the swells with a short parallax trace; «Высокая» all.
    float detail = u_psc[7].y;
    vec3 toEye = u_psc[5].xyz - world;

    // How strong the waves are here: a warped noise drifting over the plane.
    float variation = 1.0;
    if (detail > 0.5)
    {
        vec2 base = world.xz * 0.4;
        vec2 warp = vec2(wdmFbm(base * 0.73 + vec2(t * 0.6 * 0.31, -t * 0.6 * 0.27) + vec2(13.7, 91.2)),
                         wdmFbm(base * 0.81 + vec2(-t * 0.6 * 0.23, t * 0.6 * 0.34) + vec2(77.4, 28.6))) *
                        2.0 -
                    1.0;
        variation = 2.0 * wdmFbm(base + vec2(t * 0.8, t * 0.8 * 0.37) + warp * 0.55);
    }
    float detailActivity = clamp(activity * variation, 0.0, 2.0);

    vec2 waveXz = world.xz;
    vec2 waveUv = uv;
    vec3 swell = vec3(0.0, 0.0, 1.0);
    if (detail > 0.5)
    {
        // The swells on the warped plane.
        vec2 gw = world.xz * 0.08;
        vec2 gwarp = vec2(wdmFbm(gw + vec2(t * 0.15, -t * 0.15 * 0.37) + vec2(12.4, 91.7)),
                          wdmFbm(gw * 1.13 + vec2(-t * 0.15 * 0.29, t * 0.15 * 0.41) + vec2(71.2, 34.8))) *
                         2.0 -
                     1.0;
        vec2 gp = (world.xz + gwarp * 2.25) * 0.2;
        vec2 dir1 = vec2(1.0, 0.04), dir2 = vec2(0.85, -0.22), freq = vec2(1.15, 1.55);
        vec2 s1 = wdmSwell(gp, dir1, 0.46, freq.x, 2.0 * 2.5, t, 1.31, 0.15);
        vec2 s2 = wdmSwell(gp, dir2, 0.26, freq.y, 1.3 * 2.5, t, 4.77, 0.35);
        vec2 phase = vec2(s1.x, s2.x);
        vec2 amplitude = vec2(s1.y, s2.y);

        // The swells' parallax: the view ray in screen pixels per unit of height, traced through the swells'
        // heights in at most u_psc[7].z steps.
        vec2 ray = toEye.xz / max(max(toEye.y, 0.25 * length(toEye.xz)), 0.001);
        vec2 dx = dFdx(world.xz), dy = dFdy(world.xz);
        float det = dx.x * dy.y - dx.y * dy.x;
        vec2 rayPixels = abs(det) > 1e-10 ? vec2(ray.x * dy.y - ray.y * dy.x, dx.x * ray.y - dx.y * ray.x) / det
                                          : vec2_splat(0.0);
        vec2 phasePerHeight = dFdx(phase) * rayPixels.x + dFdy(phase) * rayPixels.y;
        vec2 uvPerHeight = dFdx(uv) * rayPixels.x + dFdy(uv) * rayPixels.y;
        float relief = 3.0 * activity * (1.0 - surfZone);
        relief *= smoothstep(0.25, 1.0, length(rayPixels) * (amplitude.x + amplitude.y) * relief);
        float hit = toEye.y > 0.0 ? wdmTraceSwell(phase, amplitude * relief, phasePerHeight, u_psc[7].z) : 0.0;
        waveXz = world.xz + ray * hit;
        waveUv = uv + uvPerHeight * hit;
        swell = wdmStrength(wdmSwellNormal(phase + phasePerHeight * hit, amplitude, dir1, dir2, freq),
                            clamp(0.13 * activity * mix(1.0, variation, 0.35), 0.0, 2.0));
    }

    vec3 turbulence = vec3(0.0, 0.0, 1.0);
    if (detail > 1.5)
    {
        float turbulent = clamp(wdmTurbulentHeight(waveXz, t) * activity * mix(1.0, variation, 0.45), 0.0, 1.0);
        turbulent = smoothstep(0.0, 1.0, pow(turbulent, 0.85));
        turbulence = normalize(vec3(-dFdx(turbulent) * 0.5, -dFdy(turbulent) * 0.5, 1.0));
    }

    vec3 deep = u_psc[0].rgb;
    vec3 color = mix(deep, mix(deep, u_psc[1].rgb, mask.r), WDM_DEPTH_COLOR);
    float foam = wdmSurfFoam(mask.g, maskUv, t, u_psc[1].w);
    color = mix(color, vec3_splat(1.0), foam * WDM_FOAM_ALPHA);

    vec2 mediumUv = waveUv * 0.5 + vec2(0.0, 1.0) * t * 0.03;
    vec2 smallUv = waveUv * 3.2 + normalize(vec2(0.3, 1.0)) * t * 0.03;
    vec3 medium = wdmStrength(texture2D(s_tex1, mediumUv).xyz * 2.0 - 1.0,
                              0.8 * detailActivity * mix(1.0, 1.0 - 0.525, surfZone));
    vec3 small = wdmStrength(texture2D(s_tex2, smallUv).xyz * 2.0 - 1.0,
                             0.4 * detailActivity * mix(1.0, 1.0 - 0.276, surfZone));
    vec2 foamSlope = clamp(vec2(dFdx(foam), dFdy(foam)), vec2_splat(-0.08), vec2_splat(0.08));
    vec3 n = wdmBlend(wdmBlend(wdmBlend(wdmBlend(medium, small), swell), turbulence),
                      normalize(vec3(-foamSlope * 8.0, 1.0)));

    // Tangent space of the flat sea from the screen derivatives of the world position and the normal maps' coordinates.
    vec3 up = vec3(0.0, 1.0, 0.0);
    vec3 tangent = normalize(dFdx(world) * dFdy(uv).y - dFdy(world) * dFdx(uv).y);
    vec3 bitangent = -normalize(cross(up, tangent));
    vec3 normal = normalize(tangent * n.x + bitangent * n.y + up * n.z);

    // The sun's highlight as that engine's direct light gives it (its x10 / pi: u_psc[3] is the light times 10 / pi):
    // GGX with the height-correlated Smith visibility, Schlick's Fresnel, the specular share 1 - roughness.
    vec3 L = u_psc[2].xyz;
    vec3 V = normalize(toEye);
    float roughness = clamp(mix(u_psc[6].w + 0.01, u_psc[6].w, activity), 0.045, 1.0);
    float nl = max(dot(normal, L), 0.0);
    float nv = max(dot(normal, V), 0.001);
    vec3 H = normalize(V + L);
    float alpha = max(roughness * roughness, 0.002025);
    float a2 = alpha * alpha;
    float nh = max(dot(normal, H), 0.0);
    float d = max(nh * nh * a2 + (1.0 - nh * nh), 1e-7);
    float distribution = a2 / (WDM_PI * d * d);
    float visibility = 0.5 / max(nl * sqrt(nv * nv * (1.0 - a2) + a2) + nv * sqrt(nl * nl * (1.0 - a2) + a2), 1e-7);
    float x = 1.0 - max(dot(H, V), 0.0);
    float fresnel = (0.04 + 0.96 * x * x * x * x * x) * (1.0 - roughness);
    vec3 highlight = u_psc[3].rgb * (WDM_PI * fresnel * distribution * visibility * nl);
    // The glint: the sun's reflection towards the eye to the engine's power, times the preset's ambient.
    vec3 glint = u_psc[6].rgb * pow(max(dot(reflect(-L, normal), V), 0.0), u_psc[7].x);
    vec3 light = color * (u_psc[3].rgb * nl * (1.0 - fresnel) + u_psc[4].rgb) + highlight + glint;
    PORT_PS_OUTPUT(vec4(fxSceneLight(light * u_fxSceneOut.x), 1.0));
}
