$input v_color0, v_color1, v_texcoord0, v_texcoord1, v_texcoord2, v_texcoord3, v_texcoord4, v_fog
// The world map's own sea model (a game's "wdm_material"; technique WdmMapSea, vs_port_wdmsea), lit forward:
// - colour: the hour's deep colour, 70 % of the way to the shallow one by the mask's depth (R);
// - surf: foam fronts that run across the mask's surf band (G) from the open sea to the shore, about one a second,
//   broken into strands by noise and by the material's foam noise map;
// - relief: the medium and small normal maps drifting over the first texture coordinates; on «Средняя» and up two
//   swells over the world plane with their parallax traced along the view, on «Высокая» ridged wind-driven chop; all
//   scaled by the mask's wave activity (B), calmer in the surf;
// - light: Lambert under the sun and the fill; the sun's GGX highlight (F0 0.04) at the map's roughness, and a sharp
//   Phong glint of the sun in the preset's ambient; times the exposure. The sky and the ships are not reflected.
// The material's large normal map and cloud textures are not read: neither is bound.
#define FF_SCENE_ENCODED 1 // the light is written in the picture's encoding below
#include "port_ps.sh"
#include "fx_scene_out.sh"
#include "sea_noise.sh"
SAMPLER2D(s_tex0, 0); // the ocean mask (second texture coordinates): R depth, G surf, B wave activity
SAMPLER2D(s_tex1, 1); // the medium normal map
SAMPLER2D(s_tex2, 2); // the small normal map
SAMPLER2D(s_tex3, 3); // the foam noise map
// u_psc (WdmMapSea::LRender): [0] rgb the deep colour, w the clock (seconds); [1] rgb the shallow colour, w the foam's
// strength; [2] xyz towards the sun (world); [3] rgb the sun's light on surfaces; [4] rgb the fill; [5] xyz the eye;
// [6] rgb the preset's ambient (colour times intensity), w the roughness; [7] x the glint's Phong power, y the quality
// preset (0 «Низкая», 1 «Средняя», 2 «Высокая»), z the parallax trace's most steps.

#define WDM_PI 3.14159265
// The mask's surf band: where G starts and stops counting as surf.
#define WDM_SURF_FROM 0.5
#define WDM_SURF_TO 0.9

// Fractal sums of the value noise, each octave twice as fine, half as strong and moved off the last's grid.
float wdmOctaves(vec2 p, int count)
{
    float sum = 0.0;
    float weight = 0.5;
    float total = 0.0;
    for (int i = 0; i < 4; ++i)
    {
        if (i >= count)
            break;
        sum += weight * seaValueNoise(p);
        total += weight;
        p = p * 2.0 + vec2(7.0, 13.0);
        weight *= 0.5;
    }
    return sum / total;
}

// The plane bent by a slow noise flow: two noise channels drifting with the clock push the point by up to `reach`.
vec2 wdmWarp(vec2 p, float scale, float reach, float t, vec2 drift)
{
    return p + reach * (seaValueNoise2(p * scale + drift * t) * 2.0 - 1.0);
}

// A normal as a tangent-space slope (x, y over z = 1), so relief layers add by their slopes.
vec2 wdmSlope(vec3 n, float strength)
{
    return n.xy / max(n.z, 0.05) * strength;
}

// ---- swells ----
// Two long swells across the world plane, each a sine train whose phase wanders with a slow noise and whose crests
// break into lengths. x the phases, y their amplitudes; `heading` the two directions.
void wdmSwells(vec2 p, float t, out vec2 phase, out vec2 amplitude, out vec4 heading)
{
    heading = vec4(normalize(vec2(1.0, 0.05)), normalize(vec2(0.9, -0.25)));
    vec2 k = vec2(1.1, 1.6);
    vec2 speed = vec2(5.0, 3.3);
    vec2 wander = vec2(wdmOctaves(p * 0.05 + vec2(0.05, -0.03) * t, 3), wdmOctaves(p * 0.05 + vec2(31.0, 17.0), 3));
    phase = vec2(dot(p, heading.xy), dot(p, heading.zw)) * k + speed * t + (wander * 2.0 - 1.0) * 1.2;
    // The crests break where a noise stretched along them falls low.
    vec2 along1 = vec2(dot(p, vec2(-heading.y, heading.x)), dot(p, heading.xy) * 0.35) * 0.07;
    vec2 along2 = vec2(dot(p, vec2(-heading.w, heading.z)), dot(p, heading.zw) * 0.35) * 0.07;
    vec2 breaks = vec2(wdmOctaves(along1 + vec2(0.04, -0.02) * t, 3), wdmOctaves(along2 + vec2(53.0, 7.0), 3));
    amplitude = vec2(0.45, 0.25) * mix(vec2_splat(1.0), smoothstep(0.4, 0.95, breaks), vec2(0.1, 0.25));
}

float wdmSwellHeight(vec2 phase, vec2 amplitude)
{
    return dot(amplitude, sin(phase));
}

// The height where the view ray first meets the swells, marching down from their crests in at most `limit` steps
// and refining the last step by the secant (parallax occlusion mapping, Tatarchuk, "Dynamic Parallax Occlusion
// Mapping with Approximate Soft Shadows", 2006). `perHeight` the phases' change per unit of height along the ray.
float wdmSwellHit(vec2 phase, vec2 amplitude, vec2 perHeight, float limit)
{
    float top = amplitude.x + amplitude.y;
    if (top <= 0.0)
        return 0.0;
    float span = 2.0 * top * max(abs(perHeight.x), abs(perHeight.y));
    float steps = clamp(ceil(span * 2.0), 3.0, limit);
    float above = top - wdmSwellHeight(phase + top * perHeight, amplitude);
    float height = top;
    for (int i = 1; i <= 16; ++i)
    {
        if (float(i) > steps)
            break;
        float next = top - 2.0 * top * float(i) / steps;
        float gap = next - wdmSwellHeight(phase + next * perHeight, amplitude);
        if (gap <= 0.0)
            return height + (next - height) * above / max(above - gap, 1e-6);
        height = next;
        above = gap;
    }
    return -top;
}

// The swells' rise per unit of the plane at `phase`: their crests narrowed by blending each cosine a third of the way to its signed square.
vec2 wdmSwellSlope(vec2 phase, vec2 amplitude, vec4 heading, vec2 k)
{
    vec2 c = cos(phase);
    vec2 narrow = mix(c, c * abs(c), 0.35) * amplitude * k;
    return heading.xy * narrow.x + heading.zw * narrow.y;
}

// ---- chop ----
// Ridged noise (1 - |2 n - 1|: Musgrave's ridged multifractal, in "Texturing and Modeling: A Procedural Approach",
// 2003) stretched along the wind, two drifting copies cross-fading so the ridges change shape.
float wdmRidges(vec2 p, vec2 wind, float rate, float t, vec2 seed)
{
    vec2 side = vec2(-wind.y, wind.x);
    vec2 q = vec2(dot(p, wind) * 1.4, dot(p, side) * 0.7);
    vec2 a = q + (wind * 1.3 + vec2(0.4, -0.2)) * rate * t + seed;
    vec2 b = q * 1.3 - (wind * 0.6 + vec2(0.25, -0.4)) * rate * t + seed.yx * 1.7;
    float ra = 1.0 - abs(2.0 * wdmOctaves(a, 2) - 1.0);
    float rb = 1.0 - abs(2.0 * wdmOctaves(b, 2) - 1.0);
    float blend = 0.5 + 0.5 * sin(t * rate * 2.2 + seed.x);
    return pow(clamp(mix(ra, rb, blend), 0.0, 1.0), 2.2);
}

// The chop's height (0..1) at `xz`: three ridge layers of falling size on a plane bent by a slow flow, gathered in
// patches that drift with the clock.
float wdmChop(vec2 xz, float t)
{
    vec2 wind = normalize(vec2(0.9, 0.25));
    vec2 p = wdmWarp(xz * 0.06, 0.15, 0.5, t, vec2(0.02, -0.015));
    float h = 0.6 * wdmRidges(p, wind, 0.5, t, vec2(11.0, 47.0)) +
              0.3 * wdmRidges(p * 1.9, normalize(vec2(0.8, 0.35)), 0.4, t, vec2(73.0, 19.0)) +
              0.05 * wdmRidges(p * 3.4, normalize(vec2(1.0, -0.1)), 0.3, t, vec2(31.0, 92.0));
    float patches = wdmOctaves(xz * 0.008 + wind * 0.1 * t, 2);
    return clamp(h * mix(1.0, patches, 0.4) * 0.7, 0.0, 1.0);
}

// ---- surf ----
// The share of a foam front at `front` (0 the band's sea edge, 1 the shore) that covers `place` across the band:
// a steep face shoreward of the front's position and a tail fading behind it.
float wdmFrontShape(float place, float front)
{
    float behind = front - place;
    return smoothstep(-0.01, 0.0, behind) * pow(1.0 - smoothstep(0.03, 0.28, behind), 1.25);
}

// The strands the front of wave `index` is broken into: two noises over the mask and the foam noise map.
float wdmStrands(vec2 uv, float index)
{
    vec2 shift = seaCellHash(vec2(index, 3.0)) * 64.0;
    float n = max(seaValueNoise(uv * 200.0 + shift), seaValueNoise(uv * 330.0 - shift));
    float strands = smoothstep(0.55, 0.8, n);
    float map = smoothstep(0.5, 0.95, texture2D(s_tex3, uv * 16.0 + seaCellHash(vec2(index, 4.0))).r);
    return strands * mix(1.0, map, 0.85);
}

// The surf's foam: fronts leave the band's sea edge every 1 / 0.95 s and cross it at 0.7 of its width per second;
// each fades to three quarters as it nears the shore. Its ripple, strands and fade are its own wave's, so nothing of it
// jumps when the next one leaves.
float wdmSurf(float surf, vec2 uv, float t, float strength)
{
    float zone = smoothstep(WDM_SURF_FROM, WDM_SURF_FROM + 0.08, surf) *
                 (1.0 - smoothstep(WDM_SURF_TO - 0.06, WDM_SURF_TO, surf));
    if (zone <= 0.0)
        return 0.0;
    float index = floor(t * 0.95);
    float place = 0.0;
    float foam = 0.0;
    for (int i = 0; i < 2; ++i)
    {
        float wave = index - float(i);
        float front = (t - wave / 0.95) * 0.7;
        float ripple = texture2D(s_tex3, uv * 5.0 + seaCellHash(vec2(wave, 5.0))).r - 0.5;
        place = clamp((surf + 0.003 * ripple - WDM_SURF_FROM) / (WDM_SURF_TO - WDM_SURF_FROM), 0.0, 1.0);
        float shown = mix(1.0, 0.75, smoothstep(0.5, 0.95, front)) * smoothstep(0.08, 0.36, place);
        if (front > -0.1 && front < 1.3)
            foam = max(foam, shown * wdmFrontShape(place, front) * wdmStrands(uv, wave));
    }
    return clamp(foam * zone * strength, 0.0, 1.0);
}

// ---- light ----
// The sun's GGX highlight with the height-correlated Smith visibility in the arrangement of Filament's
// documentation (Guy and Agopian, "Physically Based Rendering in Filament", 4.4), Schlick's Fresnel at F0 0.04
// times the specular share 1 - roughness. `fresnel` is returned for the diffuse's share.
float wdmHighlight(vec3 n, vec3 v, vec3 l, float roughness, out float fresnel)
{
    vec3 h = normalize(v + l);
    float nl = max(dot(n, l), 0.0);
    float nv = max(dot(n, v), 0.001);
    float nh = max(dot(n, h), 0.0);
    float a = max(roughness * roughness, 0.045 * 0.045);
    float a2 = a * a;
    float lobe = nh * nh * (a2 - 1.0) + 1.0;
    float distribution = a2 / (WDM_PI * max(lobe * lobe, 1e-7));
    float lambdaV = nl * sqrt((nv - a2 * nv) * nv + a2);
    float lambdaL = nv * sqrt((nl - a2 * nl) * nl + a2);
    float visibility = 0.5 / max(lambdaV + lambdaL, 1e-7);
    float m = 1.0 - max(dot(h, v), 0.0);
    float m2 = m * m;
    fresnel = (0.04 + 0.96 * m2 * m2 * m) * (1.0 - roughness);
    return WDM_PI * fresnel * distribution * visibility * nl;
}

void main()
{
    vec2 uv = v_texcoord0.xy;
    vec2 maskUv = v_texcoord0.zw;
    vec3 world = v_texcoord1.xyz;
    float t = u_psc[0].w;
    float quality = u_psc[7].y; // «Низкая» the colour, the foam and the normal maps; «Средняя» + swells; «Высокая» + chop
    vec3 eyeward = u_psc[5].xyz - world;

    vec4 mask = texture2D(s_tex0, maskUv);
    float activity = mix(0.1, 1.0, clamp(mask.b, 0.0, 1.0));
    float surfShare = smoothstep(WDM_SURF_FROM, WDM_SURF_TO, mask.g);

    // How lively the waves are here: a noise over the bent plane, about 1 on average.
    float liveliness = 1.0;
    if (quality > 0.5)
    {
        vec2 p = wdmWarp(world.xz * 0.4, 0.75, 0.55, t, vec2(0.18, -0.15));
        liveliness = 2.0 * wdmOctaves(p + vec2(0.8, 0.3) * t, 4);
    }
    float lively = clamp(activity * liveliness, 0.0, 2.0);

    vec2 relief = vec2_splat(0.0);
    vec2 reliefUv = uv;
    vec2 chopXz = world.xz;
    if (quality > 0.5)
    {
        vec2 plane = wdmWarp(world.xz, 0.08, 2.2, t, vec2(0.15, -0.06)) * 0.2;
        vec2 phase, amplitude;
        vec4 heading;
        wdmSwells(plane, t, phase, amplitude, heading);
        // The view ray in pixels per unit of height (the screen derivatives of the world plane inverted), and the
        // swells' phases and the normal maps' coordinates along it.
        vec2 ray = eyeward.xz / max(max(eyeward.y, 0.25 * length(eyeward.xz)), 0.001);
        vec2 px = dFdx(world.xz), py = dFdy(world.xz);
        float det = px.x * py.y - px.y * py.x;
        vec2 rayPixels = abs(det) > 1e-10 ? vec2(ray.x * py.y - ray.y * py.x, px.x * ray.y - px.y * ray.x) / det
                                          : vec2_splat(0.0);
        vec2 phasePerHeight = dFdx(phase) * rayPixels.x + dFdy(phase) * rayPixels.y;
        float depth = 3.0 * activity * (1.0 - surfShare);
        depth *= smoothstep(0.25, 1.0, length(rayPixels) * (amplitude.x + amplitude.y) * depth);
        float hit = eyeward.y > 0.0 ? wdmSwellHit(phase, amplitude * depth, phasePerHeight, u_psc[7].z) : 0.0;
        chopXz = world.xz + ray * hit;
        reliefUv = uv + (dFdx(uv) * rayPixels.x + dFdy(uv) * rayPixels.y) * hit;
        float swellStrength = clamp(0.13 * activity * mix(1.0, liveliness, 0.35), 0.0, 2.0);
        relief -= swellStrength * wdmSwellSlope(phase + phasePerHeight * hit, amplitude, heading, vec2(1.1, 1.6));
    }
    if (quality > 1.5)
    {
        float chop = clamp(wdmChop(chopXz, t) * activity * mix(1.0, liveliness, 0.45), 0.0, 1.0);
        chop = smoothstep(0.0, 1.0, pow(chop, 0.85));
        relief -= 0.5 * vec2(dFdx(chop), dFdy(chop));
    }

    vec3 color = mix(u_psc[0].rgb, u_psc[1].rgb, 0.7 * mask.r);
    float foam = wdmSurf(mask.g, maskUv, t, u_psc[1].w);
    color = mix(color, vec3_splat(1.0), 0.8 * foam);

    vec2 medium = reliefUv * 0.5 + vec2(0.0, 0.03) * t;
    vec2 small = reliefUv * 3.2 + vec2(0.0087, 0.0287) * t;
    relief += wdmSlope(texture2D(s_tex1, medium).xyz * 2.0 - 1.0, 0.8 * lively * (1.0 - 0.5 * surfShare));
    relief += wdmSlope(texture2D(s_tex2, small).xyz * 2.0 - 1.0, 0.4 * lively * (1.0 - 0.3 * surfShare));
    // The foam's own edge, a little raised.
    relief -= 8.0 * clamp(vec2(dFdx(foam), dFdy(foam)), vec2_splat(-0.08), vec2_splat(0.08));

    // The flat sea's tangent frame: the world's change along the normal maps' u, from the screen derivatives.
    vec3 up = vec3(0.0, 1.0, 0.0);
    vec3 alongU = normalize(dFdx(world) * dFdy(uv).y - dFdy(world) * dFdx(uv).y);
    vec3 alongV = normalize(cross(alongU, up));
    vec3 normal = normalize(alongU * relief.x + alongV * relief.y + up);

    vec3 l = u_psc[2].xyz;
    vec3 v = normalize(eyeward);
    float roughness = clamp(u_psc[6].w + 0.01 * (1.0 - activity), 0.045, 1.0);
    float fresnel;
    vec3 highlight = u_psc[3].rgb * wdmHighlight(normal, v, l, roughness, fresnel);
    vec3 glint = u_psc[6].rgb * pow(max(dot(reflect(-l, normal), v), 0.0), u_psc[7].x);
    vec3 lit = u_psc[3].rgb * max(dot(normal, l), 0.0) * (1.0 - fresnel) + u_psc[4].rgb;
    vec3 light = color * lit + highlight + glint;
    PORT_PS_OUTPUT(vec4(fxSceneLight(light * u_fxSceneOut.x), 1.0));
}
