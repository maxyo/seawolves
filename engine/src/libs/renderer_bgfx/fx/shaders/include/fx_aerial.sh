// Aerial perspective for the fixed-function emulator (FX_AERIAL), replacing the plain distance fog:
// distant geometry loses saturation and takes the colour of the horizon, and a layer of haze lies over the
// sea and in valleys. Density and colour come from the game's fog (fx::Sky::BindAerial).
//     color.rgb = fxAerial(color.rgb, P);      // P: view-space position; colours in the pipeline's gamma space
#ifndef FX_AERIAL_SH
#define FX_AERIAL_SH

// [0] rgb: haze colour (gamma space), w: fog density per metre (the game's)
// [1] x: extra density of the height haze at the camera's height, y: 1 / haze layer thickness, z: desaturation, w: maximum opacity
// [2] xyz: world up in view space
uniform vec4 u_fxAerial[3];

vec3 fxAerial(vec3 color, vec3 P)
{
    float dist = length(P);
    // Height haze thins out exponentially with height: integrate it along the ray from the eye.
    float rise = dot(P, u_fxAerial[2].xyz) * u_fxAerial[1].y;
    float layer = abs(rise) > 1e-3 ? (1.0 - exp(-rise)) / rise : 1.0;
    float haze = 1.0 - exp(-dist * (u_fxAerial[0].w + u_fxAerial[1].x * layer));
    haze = min(haze, u_fxAerial[1].w);
    float grey = dot(color, vec3(0.2126, 0.7152, 0.0722));
    color = mix(color, vec3_splat(grey), u_fxAerial[1].z * haze);
    return mix(color, u_fxAerial[0].rgb, haze);
}

// The haze of a game whose fog takes the drawn sky's colour round the horizon (fx::SkyState::haze_terms, set by
// Lighting for every fogged draw; all zero: the device's fog colour as it is, no start, no cap):
// [0] xyz: the horizon's colour toward a direction over its mean, both gamma 2 like the device's fog colour, less 1
//     (the constant term), w: 1 - the haze's maximum opacity
// [1] xyz: the same, the term in the cosine of the direction's azimuth to the sun's, w: the haze's start (metres)
// [2] xyz: the term in that cosine squared
// [3] xy: the sun's horizontal direction (world x, z), for a shader that knows its directions in the world
// An interior has no sky (effects::Host leaves Lighting without one): its draws take no aerial fog and their haze is
// all zero, so the interior programs (FX_FF_INTERIOR) do not declare it, like the other outdoor uniforms.
#ifdef FX_FF_INTERIOR
#define FX_HAZE(i) vec4_splat(0.0)
#else
uniform vec4 u_fxHaze[4];
#define FX_HAZE(i) u_fxHaze[i]
#endif

// The device's fog colour `fogColor` (the horizon's mean) as the horizon shows it in a direction at the cosine
// `toSun` of its azimuth to the sun's: the bright side of a low sun does not tint the land opposite it.
vec3 fxHazeColour(vec3 fogColor, float toSun)
{
    vec3 ratio = vec3_splat(1.0) + FX_HAZE(0).xyz + toSun * (FX_HAZE(1).xyz + toSun * FX_HAZE(2).xyz);
    return min(fogColor * max(ratio, vec3_splat(0.0)), vec3_splat(1.0));
}

// The fixed-function emulator's form (fog mode 5 of the renderer's ff_finish.sh): the draw's own exp fog (colour,
// density per metre, fog distance), so the game's fog overrides (islands, grass) stay and lit, baked and unlit draws
// fade alike. The haze layer only redistributes it with height: a ray at the eye's height keeps exactly the game's
// fog, rays climbing out of the layer (mountains, masts) get less, rays going down a little more; distant colours
// lose some saturation. `rise`: height of the point above the eye. `haze` (ComputeAerialFogHaze): x: haze density
// relative to the fog density at the eye's height, y: 1 / haze layer thickness. The fog begins at the haze's start
// and covers at most its maximum opacity (u_fxHaze), so far land keeps some of its relief.
#define FX_AERIAL_FOG_DESATURATION 0.3 // fx::kAerialFogDesaturation
vec3 fxAerialFog(vec3 color, vec3 fogColor, float density, float dist, float rise, vec2 haze)
{
    float r = rise * haze.y;
    float layer = abs(r) > 1e-3 ? (1.0 - exp(-r)) / r : 1.0;
    float reach = max(dist - FX_HAZE(1).w, 0.0);
    float amount = (1.0 - FX_HAZE(0).w) * (1.0 - exp(-reach * density * (1.0 + haze.x * layer) / (1.0 + haze.x)));
    float grey = dot(color, vec3(0.2126, 0.7152, 0.0722));
    color = mix(color, vec3_splat(grey), FX_AERIAL_FOG_DESATURATION * amount);
    return mix(color, fogColor, amount);
}
#endif
