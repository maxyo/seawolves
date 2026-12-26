$input v_wpos
// The drawn sky (fx::Sky::Draw; renderer_bgfx/README.md, "Sky"): the atmosphere about the sun and about the moon, the
// stars, the sun's and the moon's discs, the clouds, the haze band at the horizon and the height fog, in linear light
// times the scene's exposure, compressed into the picture as the material programs are. fx::ClearSkyRadiance is its CPU
// side; change both together.
#include "fx_common.sh"
#include "fx_scene_out.sh"

SAMPLER2D(s_fxSunDisc, 1); // the game's sun and moon sprites (fx::Sky::SetDiscs)
SAMPLER2D(s_fxMoonDisc, 2);
// The cloud layers (fx::Sky::SetCloudLayers: a game's, or made by GenerateClouds), sRGB textures: A the response to
// light from +x, +y, +z with the opacity in alpha, B the response to light from -x, -y, -z with the ambient response
// in alpha.
SAMPLERCUBE(s_fxCloudBaseA, 3);
SAMPLERCUBE(s_fxCloudBaseB, 4);
SAMPLERCUBE(s_fxCloudUpperA, 5);
SAMPLERCUBE(s_fxCloudUpperB, 6);
SAMPLERCUBE(s_fxCloudRainA, 7);
SAMPLERCUBE(s_fxCloudRainB, 8);
// The generated layers' cubes before they were made anew for their drift (fx::Sky::FollowDrift), faded out from.
SAMPLERCUBE(s_fxCloudOldBaseA, 9);
SAMPLERCUBE(s_fxCloudOldBaseB, 10);
SAMPLERCUBE(s_fxCloudOldUpperA, 11);
SAMPLERCUBE(s_fxCloudOldUpperB, 12);
SAMPLERCUBE(s_fxCloudOldRainA, 13);
SAMPLERCUBE(s_fxCloudOldRainB, 14);

// [0] xyz towards the sun, w the sky's daylight (1 day .. 0 night)
// [1] xyz towards the moon, w the scene's exposure
// [2] rgb the day sky's radiance, w the stars' density (0..1: the share of cells without a star)
// [3] rgb the night sky's radiance, w unused
// [4] rgb the sun's light (linear), w its disc's half size (tangent of the angle; 0: no disc)
// [5] rgb the moon's light, w its disc's half size
// [6] haze: x opacity at the horizon, y 1 / the sine of its height, z 1 / its edge's fade
// [7] fog: x density per metre at its base, y the base's height, z 1 / the layer's thickness (0: even), w most opacity
// [8] fog: x where it begins, y how far the sky stands (0: no fog over the sky), z the eye's height
// [9] rgb the fog's colour
// [10] xy cos and sin of the camera's yaw (the sun's sprite turns with it), z 1: Caribbean Legend 2.0's cloud terms
//      (sky_model.hpp GameCloudTerms), w the generated upper layer's face size (texels; 0 for a game's layers)
// [11] xyz the upper, base and rain layers' opacity: where their alpha passes this, w the rain clouds' cover
// [12] xyz times this (a game's layers 0 and 1: the alpha itself), w the generated layers' detail
//      (fx::kGeneratedCloudDetail; 0 for a game's layers)
// [13] the clouds' look: x their radiance multiplier, y how much of the textured base and upper layers shows, z the
//      thin edges' light multiplier, w the share of dawn and sunset in the hour
// [14] transmission: x the sun's strength, y the moon's, z the sun's radius, w the moon's (degrees)
// [15] the low sun: x its light multiplier, y its light on the clouds' bases, z its warmth, w its colour on the edges
// [16] the day: x the sun's light, y the sky's light, z the sky's tint of it, w the sun's light's contrast
// [17] the twilight: x its strength away from the sun, y the width of that side (degrees), z its ambient light;
//      w the sky's light on the clouds
// [18] rgb the twilight's tint, w the moon's light on the clouds
// [19] rgb the fill light's colour, w its intensity
// [20..22] the upper, base and rain layers: xy the cosine and sine of its turn, z its radiance scale (0: no cubes),
//      w its ambient response's scale (below 0: the mean of its six responses)
// [23..30] rgb the haze band's colour at the azimuths 0, 45 .. 315 degrees from +x towards +z
// [31] rgb the sky's mean light times the fog's tint of it, added to its colour (fx::SkyState::mean)
// [32] rgb the clear sky's light on a generated layer's cloud (fx::SkyState::cloud_light; 0 for a game's layers), w the
//      generated base layer's face size
// [33] xy the generated upper layer's drift since its cubes were made over the height it moves at
//      (fx::kDriftHeight), zw the base layer's; [34] xy the rain layer's, z the base layer's new cubes' share while
//      they fade in, w the upper layer's; [35], [36] xy the same drifts for the cubes they fade in from, [36] z the
//      rain layer's share (drifts all 0 and shares 1 for a game's own layers)
// [37..43] the clear sky's grade (environment::SkyLook, fxSkyLook): [37] rgb the tint, w the exposure (stops);
//      [38] x saturation, y contrast, z the gradient's strength, w 1 = the grade is on; [39] rgb the zenith's colour,
//      w the gradient's power; [40] rgb the horizon's, w the sine of the gradient's height; [41] rgb the sunset's,
//      w its strength; [42] rgb the far side's, w its strength; [43] x the sine of the sunset band's height, y the
//      cosine of its width, z the glow about a low sun, w 1 - the cosine of the glow's radius
uniform vec4 u_fxSky[44];

// ---- the clear air (fx::SkyAtmosphere) ----
// Single scattering in a planet's air (Nishita et al., "Display of the Earth taking into account atmospheric
// scattering", SIGGRAPH 1993): molecules up to FX_MOLECULE_TOP and haze up to FX_HAZE_TOP scatter, an ozone shell only
// absorbs. The haze scatters forwards by a Henyey-Greenstein lobe (Henyey and Greenstein, 1941).
#define FX_PLANET 6371000.0
#define FX_MOLECULE_TOP 8228.0
#define FX_HAZE_TOP 1800.0
#define FX_OZONE_FLOOR 30000.0
#define FX_OZONE_CEILING 38228.0
#define FX_HAZE_SCATTER 16e-6
#define FX_MOLECULE_SCATTER vec3(5.6e-6, 1.25e-5, 2.9e-5)
#define FX_OZONE_ABSORB vec3(2.0556e-6, 4.9788e-6, 2.136e-7)

// Metres from the ground to the height `top` along a ray of elevation sine `s`; under the horizon the ray crosses
// the planet's far side first. Written so that no two nearly equal numbers are subtracted.
float fxAirPath(float s, float top)
{
    float q = top * (2.0 * FX_PLANET + top);
    float rise = s * FX_PLANET;
    float span = sqrt(rise * rise + q) + abs(rise);
    return rise > 0.0 ? q / span : span;
}

// The metres of molecules, of haze and of ozone along a ray of elevation sine `s`.
vec3 fxAirColumns(float s)
{
    return vec3(fxAirPath(s, FX_MOLECULE_TOP), fxAirPath(s, FX_HAZE_TOP),
                fxAirPath(s, FX_OZONE_CEILING) - fxAirPath(s, FX_OZONE_FLOOR));
}

// Their extinction: the optical depth per channel.
vec3 fxExtinction(vec3 columns)
{
    return FX_MOLECULE_SCATTER * columns.x + vec3_splat(FX_HAZE_SCATTER * columns.y) + FX_OZONE_ABSORB * columns.z;
}

// The share of the light that a point along the view passes on: e^-t averaged over the optical depths t between the
// view's column and the light's, (e^-a - e^-b) / (b - a); its series where the two nearly meet.
vec3 fxPassedShare(vec3 a, vec3 b)
{
    vec3 gap = abs(a - b);
    vec3 series = 1.0 - gap * (0.5 - gap / 6.0);
    vec3 exact = (1.0 - exp(-gap)) / max(gap, vec3_splat(1e-6));
    return exp(-min(a, b)) * mix(exact, series, step(gap, vec3_splat(0.01)));
}

// The haze's lobe towards the eye at the cosine `mu` from the light; it narrows as the light rises (`height`).
float fxHazeLobe(float mu, float height)
{
    float g = 0.776 - 0.15 * height;
    return (0.512 + 0.1 * height) * (1.0 - g * g) * pow(1.0 + g * g - 2.0 * g * mu, -1.5);
}

// An elevation below 0.03 eased onto the horizon (a smooth maximum with 0): the sun keeps
// lighting the upper air for a while after it has set.
float fxGrazingElevation(float y)
{
    return 0.5 * (y + sqrt(y * y + 0.0009));
}

// 1 with the light at or under the horizon, 0 from the elevation sine `top` up, a half cosine between.
float fxLowLight(float y, float top)
{
    return 0.5 + 0.5 * cos(3.14159265 * clamp(y / top, 0.0, 1.0));
}

// The colour the light keeps after the extinction `depth` (scaled by 1.5 for the longer way the sky's light takes),
// its strongest channel 1.
vec3 fxReddening(vec3 depth)
{
    return exp(-1.5 * (depth - min(depth.r, min(depth.g, depth.b))));
}

// The cosine between two directions' bearings.
float fxBearingCos(vec3 a, vec3 b)
{
    return dot(a.xz, b.xz) / max(length(a.xz) * length(b.xz), 0.0001);
}

float fxMax3(vec3 v)
{
    return max(v.r, max(v.g, v.b));
}

// Evening and dawn: under a sun below 25 degrees the sky is graded towards the colours of a
// clear twilight: the reddened sunlight low on the sun's side, the molecules' blue overhead and, low on the far side,
// a rose band of the two (the anti-twilight arch over the Earth's shadow). From just above the horizon to 12 degrees
// under it the upper air keeps an afterglow.
vec3 fxEveningSky(vec3 sky, vec3 dir, vec3 sun, vec3 reddened)
{
    float setting = fxLowLight(sun.y, 0.42);
    if (setting <= 0.0)
        return sky;
    float low = exp(-3.0 * abs(dir.y));
    float facing = 0.5 + 0.5 * fxBearingCos(dir, sun);
    vec3 blue = FX_MOLECULE_SCATTER / FX_MOLECULE_SCATTER.b;
    vec3 overhead = mix(blue, 0.5 * (reddened + blue), low);
    vec3 tone = mix(overhead, mix(reddened, vec3(1.0, 0.45, 0.2), 0.35), low * facing * facing);
    vec3 toned = mix(sky, fxMax3(sky) * tone, setting * (0.55 + 0.35 * low));
    float afterglow = max(sin(3.14159265 * clamp((sun.y + 0.21) * 2.5, 0.0, 1.0)), 0.0);
    return toned + u_fxSky[2].rgb * mix(blue * 0.085, tone * 0.16, low) * afterglow;
}

// The sky along `dir` lit from `light`, by the sun (`bySun`) with the day's radiance or by the moon with the night's;
// w: the extinction towards the light (red), which dims the moon's halo.
vec4 fxAtmosphere(vec3 dir, vec3 light, bool bySun)
{
    vec3 columns = fxAirColumns(dir.y);
    vec3 towardsLight = fxExtinction(fxAirColumns(bySun ? fxGrazingElevation(light.y) : light.y));
    vec3 passed = fxPassedShare(fxExtinction(columns), towardsLight) * (0.6 + 0.3 * light.y);
    float mu = max(dot(dir, light), 0.0);
    vec3 molecules = FX_MOLECULE_SCATTER * (columns.x * (1.12 + 0.4 * mu * mu));
    float haze = FX_HAZE_SCATTER * columns.y * fxHazeLobe(mu, light.y);
    vec3 night = clamp(u_fxSky[3].rgb * (molecules + haze) * passed, 0.0, 100.5);
    if (!bySun)
        return vec4(night, towardsLight.x);
    vec3 reddened = fxReddening(towardsLight);
    // A setting sun's forward glare in the haze dims and reddens with its light.
    vec3 hazeTint = mix(vec3_splat(0.82), 0.3 * reddened, fxLowLight(light.y, 0.3));
    vec3 sky = clamp(u_fxSky[2].rgb * (molecules + haze * hazeTint) * passed, 0.0, 100.5);
    sky = fxEveningSky(sky, dir, light, reddened);
    return vec4(sky, towardsLight.x);
}

// The sky about the sun by day, about the moon by night, blended by the daylight.
vec4 fxSkyAtmosphere(vec3 dir)
{
    float day = u_fxSky[0].w;
    vec4 bySunSky = day > 0.0 ? fxAtmosphere(dir, u_fxSky[0].xyz, true) : vec4_splat(0.0);
    vec4 byMoon = day < 1.0 ? fxAtmosphere(dir, u_fxSky[1].xyz, false) : vec4_splat(0.0);
    return mix(byMoon, bySunSky, day);
}

// ---- the clear sky's grade ----
// `colour` in the hue of `towards`, at its own luminance.
vec3 fxRecolour(vec3 colour, vec3 towards)
{
    return towards * (fxLuma(colour) / max(fxLuma(towards), 0.0001));
}

// The clear sky `sky` along `dir` as the game's authors graded it (u_fxSky[37..43]).
vec3 fxSkyLook(vec3 sky, vec3 dir)
{
    if (u_fxSky[38].w < 0.5)
        return sky;
    vec3 sun = u_fxSky[0].xyz;
    vec4 shape = u_fxSky[43];
    vec3 colour = max(sky, vec3_splat(0.0)) * u_fxSky[37].rgb;
    float rise = pow(clamp(max(dir.y, 0.0) / max(u_fxSky[40].w, 0.001), 0.0, 1.0), u_fxSky[39].w);
    colour = mix(colour, fxRecolour(colour, mix(u_fxSky[40].rgb, u_fxSky[39].rgb, rise)), u_fxSky[38].z);

    float low = (1.0 - smoothstep(0.025, 0.42, sun.y)) * smoothstep(-0.21, -0.025, sun.y);
    float band = low * (1.0 - smoothstep(0.0, max(shape.x, 0.001), abs(dir.y)));
    float bearing = fxBearingCos(dir, sun);
    colour = mix(colour, fxRecolour(colour, u_fxSky[41].rgb), u_fxSky[41].w * band * smoothstep(shape.y, 1.0, bearing));
    colour = mix(colour, fxRecolour(colour, u_fxSky[42].rgb), u_fxSky[42].w * band * smoothstep(shape.y, 1.0, -bearing));

    colour = max(mix(vec3_splat(fxLuma(colour)), colour, u_fxSky[38].x), vec3_splat(0.0));
    float light = fxLuma(colour);
    if (light > 0.0001)
        colour *= pow(light / 0.18, u_fxSky[38].y) * 0.18 / light;
    colour = min(colour * exp2(u_fxSky[37].w), vec3_splat(60000.0));

    // About a low sun the sky brightens: a core within the radius and a faint feather to three times that angle, both
    // by the chord (1 - cosine): (1 - cos 3a) / (1 - cos a) = (1 + 2 cos a)^2.
    if (shape.z > 0.0 && dir.y > 0.0)
    {
        float away = (1.0 - clamp(dot(dir, sun), -1.0, 1.0)) / max(shape.w, 0.0001);
        float wide = 3.0 - 2.0 * shape.w;
        float core = 1.0 - smoothstep(0.0, 1.0, away);
        float feather = 1.0 - smoothstep(0.0, 1.0, away / (wide * wide));
        float shown = smoothstep(-0.07, 0.025, sun.y) * (1.0 - smoothstep(0.22, 0.45, sun.y));
        colour *= 1.0 + shape.z * shown * mix(core * core, feather * feather, 0.25);
    }
    return colour;
}

// ---- stars ----
// Three pseudo-random numbers of a cell, from arithmetic only (no sine: its precision differs between GPUs).
vec3 fxCellHash(vec3 p)
{
    p = fract(p * vec3(0.1031, 0.11369, 0.13787));
    p += dot(p, p.yzx + 19.19);
    return fract(vec3((p.x + p.y) * p.z, (p.x + p.z) * p.y, (p.y + p.z) * p.x));
}

// A cell of 1/2500 of a unit direction holds a star when its number passes the density; the star is as bright as how
// far past, to the 60th power, each a little brighter or dimmer.
float fxStarSample(vec3 dir, float density)
{
    vec3 r = fxCellHash(floor(dir * 2500.0));
    if (density >= 1.0 || r.x < density)
        return 0.0;
    float twinkle = 0.6 + 0.4 * sin(r.y * 6.28318);
    return pow((r.x - density) / (1.0 - density), 60.0) * twinkle;
}

// Four samples within the pixel; where a pixel spans many cells, their mean.
float fxStars(vec3 dir, vec3 dx, vec3 dy)
{
    float density = clamp(u_fxSky[2].w, 0.0, 1.0);
    float mean = (1.0 - density) * (0.6 / 61.0);
    float blurred = smoothstep(4.0, 8.0, 2500.0 * max(length(dx), length(dy)));
    float stars = mean;
    if (blurred < 1.0)
    {
        dx *= 0.25;
        dy *= 0.25;
        float sum = fxStarSample(normalize(dir - dx - dy), density) + fxStarSample(normalize(dir + dx - dy), density) +
                    fxStarSample(normalize(dir - dx + dy), density) + fxStarSample(normalize(dir + dx + dy), density);
        stars = mix(sum * 0.25, mean, blurred);
    }
    return stars * smoothstep(0.0, 0.4, dir.y);
}

// ---- the sun's and the moon's discs ----
// Where `dir` falls on a sprite of half size `size` facing the eye from `centre`; outside: below 0 or above 1.
vec2 fxDiscUv(vec3 dir, vec3 centre, float size)
{
    if (dot(dir, centre) <= 0.0)
        return vec2_splat(-1.0);
    vec3 up = abs(centre.y) > 0.99 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0);
    vec3 right = normalize(cross(up, centre));
    vec3 top = cross(centre, right);
    // The sprite's top row up, as the game drew it.
    return vec2(dot(dir, right), -dot(dir, top)) / size * 0.5 + 0.5;
}

vec2 fxTurn(vec2 v, vec2 cs)
{
    return vec2(cs.x * v.x + cs.y * v.y, cs.x * v.y - cs.y * v.x);
}

// ---- the clouds' light ----
// Six-way lighting: a texel holds the light it passes on for light arriving along each of the six axes; light from
// any direction takes those of the three axes on its side weighted by its squared components, which sum to one
// (the "six-way lightmaps" of real-time smoke, e.g. Unity's VFX Graph six-way lit output).
float fxSixWayLight(vec3 plusAxes, vec3 minusAxes, vec3 l)
{
    vec3 up = max(l, vec3_splat(0.0));
    vec3 down = min(l, vec3_splat(0.0));
    return dot(plusAxes, up * up) + dot(minusAxes, down * down);
}

// `value` as a share of the texel's brightest response raised to the hour's contrast (0.5..2), on the same scale.
float fxContrast(float value, float brightest, float contrast)
{
    float scale = max(brightest, 0.0001);
    return scale * pow(clamp(value / scale, 0.0, 1.0), clamp(contrast, 0.5, 2.0));
}

// The light of the sun (`isSun` 1) or the moon seen through a cloud near it: a broad faint glow and a bright core,
// both falling off exponentially with the angle from the body counted in its radius (`radius` degrees, as 1 - cos).
// Thin cloud lets it through; under the hour-lit cloud terms dense cloud keeps its own light.
float fxSilverLining(float opacity, float facing, float bodyHeight, float strength, float radius, float isSun)
{
    float unit = max(1.0 - cos(radians(clamp(radius, 0.5, 45.0))), 0.000001);
    float off = max(1.0 - clamp(facing, -1.0, 1.0), 0.0) / unit;
    float glow = mix(0.75, 0.20, isSun) * exp(-2.7725887 * off);
    float spot = mix(1.25, 3.80, isSun) * exp(-0.6931472 * mix(24.0, 80.0, isSun) * off);
    float clear = 1.0 - clamp(opacity, 0.0, 1.0);
    float through = 1.0 - clear * clear;
    if (u_fxSky[10].z > 0.0)
        through *= 1.0 - 0.82 * smoothstep(0.42, 0.96, 1.0 - clear);
    return (glow + spot) * through * max(strength, 0.0) * smoothstep(-0.02, 0.02, bodyHeight);
}

// The larger of two values, rounded off where they come within `k` of each other: the quadratic smooth minimum of
// Inigo Quilez (iquilezles.org/articles/smin) turned into a maximum.
float fxSoftMax(float a, float b, float k)
{
    float h = max(k - abs(a - b), 0.0) / max(k, 0.000001);
    return max(a, b) + 0.25 * k * h * h;
}

// A body's light on a texel: its six-way response at the hour's contrast, or the light through the cloud near it,
// whichever is more, `toBody` in the layer's frame, `body` in the world's.
float fxBodyResponse(vec3 plusAxes, vec3 minusAxes, float brightest, float opacity, vec3 toBody, vec3 body,
                     vec3 view, vec2 lining, float isSun)
{
    float answer = fxContrast(fxSixWayLight(plusAxes, minusAxes, toBody), brightest, u_fxSky[16].w);
    float through = fxSilverLining(opacity, dot(view, body), body.y, lining.x, lining.y, isSun);
    return fxSoftMax(answer, through, 0.5 * through);
}

// The fill on the clouds: the fill's colour drawn towards the sky's own hue at the fill's luminance (by the hour's
// tint `toSky`), and its strength: with the hour-lit cloud terms weakened by the root of the sky's luminance
// (sky_model.hpp CloudFill).
vec3 fxCloudFillColour(vec3 sky, float skyLuma, float toSky)
{
    vec3 fill = u_fxSky[19].rgb;
    vec3 hue = max(sky, vec3_splat(0.0)) * (fxLuma(fill) / max(skyLuma, 0.0001));
    return mix(fill, hue, clamp(toSky, 0.0, 1.0) * smoothstep(0.0, 0.01, skyLuma));
}

float fxCloudFillStrength(float skyLuma)
{
    float fill = u_fxSky[10].z > 0.0 ? u_fxSky[19].w * sqrt(clamp(skyLuma, 0.0, 1.0)) : u_fxSky[19].w;
    return u_fxSky[17].w * max(u_fxSky[16].y, 0.0) * fill;
}

// The sun's colour on the lit side, warmed towards the evening's (by the hour's warmth `heat` and its share of
// dawn and dusk `eveningShare`), and the deeper red it puts on the undersides.
vec3 fxCloudSunColour(vec3 light, float sunHeight, float eveningShare, float heat, out vec3 underside)
{
    float strongest = fxMax3(light);
    float set = 1.0 - smoothstep(0.02, 0.22, sunHeight);
    vec3 evening = strongest * mix(vec3(1.0, 0.52, 0.16), vec3(1.0, 0.26, 0.025), set);
    underside = mix(light, strongest * vec3(1.0, 0.10, 0.015), clamp(heat, 0.0, 1.0));
    return mix(light, mix(light, evening, eveningShare), heat);
}

// How much the evening sun lights a texel's underside: its response from below, the hour's glow on the bases, seen
// towards the sun, while the sun is just over the horizon.
float fxUndersideGlow(float fromBelow, float baseGlow, vec3 view, vec3 sun, float eveningShare)
{
    float rising = smoothstep(-0.02, 0.02, sun.y) * (1.0 - smoothstep(0.0, 0.18, sun.y));
    return max(fromBelow, 0.0) * max(baseGlow, 0.0) * smoothstep(-0.35, 1.0, dot(view, sun)) * rising * eveningShare;
}

// The tint of a texel of a game's cloud files lit by its hours, while the sun is low or the moon lights the night: the
// part facing up (its upward response over both vertical ones) turns warm on the side of a low sun and pale where a
// bright moon stands in view, the sheltered part cool (sky_model.hpp CloudTopsTint).
vec3 fxCloudTopsTint(vec3 plusAxes, vec3 minusAxes, vec3 view, float eveningShare)
{
    vec3 sun = u_fxSky[0].xyz;
    vec3 moon = u_fxSky[1].xyz;
    float top = plusAxes.y / max(plusAxes.y + minusAxes.y, 0.0001);
    float exposed = smoothstep(0.46, 0.82, top);
    float lowSun = smoothstep(-0.075, 0.025, sun.y) * eveningShare;
    float moonEnergy = u_fxSky[5].w > 0.0 ? fxLuma(max(u_fxSky[5].rgb, vec3_splat(0.0))) * max(u_fxSky[18].w, 0.0)
                                          : 0.0;
    float moonInView = smoothstep(0.0, 0.018, moonEnergy) * smoothstep(0.0, 0.03, moon.y) *
                       smoothstep(-0.10, 0.95, dot(view, moon));
    vec3 warm = mix(vec3(0.83, 0.87, 0.96), vec3(1.77, 1.16, 0.78), exposed);
    vec3 pale = mix(vec3(0.78, 0.82, 0.86), vec3(1.46, 1.43, 1.35), exposed);
    float night = 1.0 - clamp(u_fxSky[0].w, 0.0, 1.0);
    return mix(vec3_splat(1.0), pale, night * moonInView * (1.0 - lowSun)) *
           mix(vec3_splat(1.0), warm, lowSun * smoothstep(-0.30, 0.94, dot(view, sun)));
}

// A cloud texel lit by the sun, the fill, the evening sky and the moon: `plusAxes`, `minusAxes` its six responses
// (times its radiance scale), `ambient` its response to the sky's light, `toSun`, `toMoon` in the layer's frame, `view`
// the view direction, `sky` the clear air behind it. The hour's terms: u_fxSky[13..19].
vec4 fxCloudShade(vec3 plusAxes, vec3 minusAxes, float opacity, float ambient, vec3 toSun, vec3 toMoon, vec3 view,
                  vec3 sky)
{
    vec4 evening = u_fxSky[15];
    vec4 farSide = u_fxSky[17];
    vec3 sun = u_fxSky[0].xyz;
    float eveningShare = clamp(u_fxSky[13].w, 0.0, 1.0);
    float brightest = fxMax3(max(plusAxes, minusAxes));
    // Thin edges take the hour's edge multiplier.
    float edges = mix(1.0, clamp(u_fxSky[13].z, 0.0, 4.0), 1.0 - smoothstep(0.20, 0.95, clamp(opacity, 0.0, 1.0)));

    float skyLuma = fxLuma(max(sky, vec3_splat(0.0)));
    vec3 fillColour = fxCloudFillColour(sky, skyLuma, u_fxSky[16].z);
    float fillStrength = fxCloudFillStrength(skyLuma);
    vec3 fromSky = ambient * fillColour * fillStrength;

    float sunlight = max(u_fxSky[16].x, 0.0) * mix(1.0, max(evening.x, 0.0), eveningShare) * edges;
    vec3 underside;
    vec3 sunColour = fxCloudSunColour(u_fxSky[4].rgb, sun.y, eveningShare, evening.z, underside);
    float sunResponse = fxBodyResponse(plusAxes, minusAxes, brightest, opacity, toSun, sun, view, u_fxSky[14].xz, 1.0);
    vec3 fromSun = sunColour * (sunResponse * sunlight);
    vec3 light = fromSun + fromSky;

    // In the evening the lit side takes the sun's colour at the brightness both lights give it.
    float sunLuma = fxLuma(max(fromSun, vec3_splat(0.0)));
    if (sunLuma > 0.00001)
    {
        float both = fxLuma(max(light, vec3_splat(0.0)));
        float lit = clamp(fxSixWayLight(plusAxes, minusAxes, toSun) / max(brightest, 0.0001), 0.0, 1.0);
        float recolour = clamp(evening.w, 0.0, 1.0) * lit * clamp(sunLuma / max(both, 0.00001), 0.0, 1.0) * eveningShare;
        light = mix(light, fromSun * (both / sunLuma), recolour);
    }
    light += underside * (fxUndersideGlow(minusAxes.g, evening.y, view, sun, eveningShare) * sunlight);

    // On the side away from an evening sun the clouds take the twilight's tinted sky light, and near the horizon the
    // sky behind them.
    float halfWidth = sin(radians(clamp(farSide.y, 15.0, 180.0) * 0.5));
    float bearing = dot(view.xz, sun.xz) / sqrt(max(dot(sun.xz, sun.xz), 0.000001));
    float away = (1.0 - smoothstep(-halfWidth, halfWidth, bearing)) * eveningShare * clamp(farSide.x, 0.0, 1.0);
    vec3 tint = clamp(u_fxSky[18].rgb, 0.0, 1.0);
    float tintLuma = min(fxLuma(max(fillColour, vec3_splat(0.0))), skyLuma) * max(farSide.z, 0.0);
    light = mix(light, ambient * fillStrength * tintLuma / max(fxLuma(tint), 0.0001) * tint, away);
    light = mix(light, sky * opacity, 0.25 * away * (1.0 - smoothstep(0.0, 0.18, abs(view.y))));

    vec3 moonGlow = u_fxSky[5].rgb;
    if (fxMax3(moonGlow) > 0.0)
        light += moonGlow * (fxBodyResponse(plusAxes, minusAxes, brightest, opacity, toMoon, u_fxSky[1].xyz, view,
                                             u_fxSky[14].yw, 0.0) *
                              edges * max(u_fxSky[18].w, 0.0));
    if (u_fxSky[10].z > 0.0)
        light *= fxCloudTopsTint(plusAxes, minusAxes, view, eveningShare);
    light *= max(u_fxSky[13].x, 0.0);
    // A generated layer takes the clear sky's own light by its ambient response (fx::SkyState::cloud_light): its
    // bases and shadowed sides are lit by the sky they stand in at every hour, never darker than it allows.
    return vec4(light + ambient * u_fxSky[32].rgb, opacity);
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

// The generated layers' detail below their texels (fx::kGeneratedCloudDetail): two octaves of value noise over the
// layer's direction in cells of about 0.5 and 0.23 degrees (a texel of the 512-texel faces is 0.18), -0.5..0.5.
float fxCloudDetail(vec3 local)
{
    vec3 p = local * 115.0;
    return fxValueNoise(p) * 0.65 + fxValueNoise(p * 2.13 + vec3(5.2, -3.1, 7.7)) * 0.35 - 0.5;
}

// A layer of premultiplied light `front` (a its opacity) in front of `behind`.
vec3 fxInFront(vec4 front, vec3 behind)
{
    return behind * (1.0 - front.a) + front.rgb;
}

// One layer along `dir` (its uniform `layer`, the cubes A and B sampled at the turned direction `local`, its alpha's
// cut `from` and `scale`, the detail at the cut, its faces' `size` in texels). The responses carry the alpha: they
// follow the opacity the cut leaves. While new cubes fade in (`fade` below 1) the detail fades with them from the old
// cubes' direction `oldLocal`, so it stays on the clouds it broke up.
vec4 fxShadeLayer(vec4 a, vec4 b, vec4 layer, float from, float scale, float detail, float size, vec3 local,
                  vec3 oldLocal, float fade, vec3 dir, vec3 sky)
{
    vec3 l = fxTurnLayer(u_fxSky[0].xyz, layer.xy);
    vec3 m = fxTurnLayer(u_fxSky[1].xyz, layer.xy);
    // A generated layer's cut spans at least the alpha's change over 1.5 of its texels (the change over a pixel over
    // the texels a pixel spans; a face's 2 units hold `size`): a narrower cut would draw the bilinear steps between
    // the texels as square, stepped edges once a texel covers several pixels.
    if (size > 0.0)
    {
        float texels = max(length(fwidth(local)) * 0.5 * size, 0.0001);
        float width = max(1.0 / scale, 1.5 * fwidth(a.a) / texels);
        from += 0.5 / scale - 0.5 * width;
        scale = 1.0 / width;
    }
    float cut = (a.a - from) * scale;
    // Within reach of the cut the detail moves the alpha by up to half `detail` of the cut's edge either way: the
    // edges no longer follow the texels.
    if (detail > 0.0 && abs(cut - 0.5) < 0.5 + 0.5 * detail)
        cut += detail * (fade < 1.0 ? mix(fxCloudDetail(oldLocal), fxCloudDetail(local), fade) : fxCloudDetail(local));
    float opacity = clamp(cut, 0.0, 1.0);
    float k = layer.z * opacity / max(a.a, 1.0 / 255.0);
    vec3 plus = a.rgb * k;
    vec3 minus = b.rgb * k;
    float ambient = layer.w >= 0.0 ? b.a * layer.w * k : dot(plus + minus, vec3_splat(1.0 / 6.0));
    return fxCloudShade(plus, minus, opacity, ambient, l, m, dir, sky);
}

// The rain layer shown by its cover (opaque, it replaces the sky): faded in evenly with Caribbean Legend 2.0's cloud
// terms, else revealed through noise; the base layer over the upper one, both shown by the hour's opacity. `passed`:
// the share of `behind` left in the result, what the clouds let through of the clear sky.
vec3 fxClouds(vec3 behind, vec3 sky, vec3 dir, out float passed)
{
    passed = 1.0;
    vec4 rain = vec4_splat(0.0);
    vec4 rainLayer = u_fxSky[22];
    // The share of the generated layers' new cubes while they fade in over the old ones (1: the new alone).
    float fade = u_fxSky[36].z;
    float cover = clamp(u_fxSky[11].w, 0.0, 1.0);
    if (cover > 0.0 && rainLayer.z > 0.0)
    {
        vec3 turned = fxTurnLayer(dir, rainLayer.xy);
        vec3 local = fxDrift(turned, u_fxSky[34].xy);
        vec3 old = fxDrift(turned, u_fxSky[36].xy);
        vec4 a = textureCubeLod(s_fxCloudRainA, local, 0.0), b = textureCubeLod(s_fxCloudRainB, local, 0.0);
        float reveal = u_fxSky[10].z > 0.0 ? cover : fxRainReveal(local, cover);
        if (fade < 1.0)
        {
            a = mix(textureCubeLod(s_fxCloudOldRainA, old, 0.0), a, fade);
            b = mix(textureCubeLod(s_fxCloudOldRainB, old, 0.0), b, fade);
            reveal = u_fxSky[10].z > 0.0 ? cover : mix(fxRainReveal(old, cover), reveal, fade);
        }
        rain = fxShadeLayer(a, b, rainLayer, u_fxSky[11].z, u_fxSky[12].z, 0.0, 0.0, local, old, fade, dir, sky) *
               reveal;
        if (rain.a >= 1.0)
        {
            passed = 0.0;
            return rain.rgb;
        }
    }
    vec3 composed = behind;
    float shown = clamp(u_fxSky[13].y, 0.0, 1.0);
    if (shown > 0.0)
    {
        vec4 baseLayer = u_fxSky[21];
        fade = u_fxSky[34].z;
        vec3 turned = fxTurnLayer(dir, baseLayer.xy);
        vec3 local = fxDrift(turned, u_fxSky[33].zw);
        vec3 old = fxDrift(turned, u_fxSky[35].zw);
        vec4 under = vec4_splat(0.0);
        if (baseLayer.z > 0.0)
        {
            vec4 a = textureCubeLod(s_fxCloudBaseA, local, 0.0), b = textureCubeLod(s_fxCloudBaseB, local, 0.0);
            if (fade < 1.0)
            {
                a = mix(textureCubeLod(s_fxCloudOldBaseA, old, 0.0), a, fade);
                b = mix(textureCubeLod(s_fxCloudOldBaseB, old, 0.0), b, fade);
            }
            under = fxShadeLayer(a, b, baseLayer, u_fxSky[11].y, u_fxSky[12].y, u_fxSky[12].w, u_fxSky[32].w, local,
                                 old, fade, dir, sky);
        }
        vec4 upperLayer = u_fxSky[20];
        float upperA = 0.0;
        if (under.a < 1.0 && upperLayer.z > 0.0)
        {
            fade = u_fxSky[34].w;
            turned = fxTurnLayer(dir, upperLayer.xy);
            local = fxDrift(turned, u_fxSky[33].xy);
            old = fxDrift(turned, u_fxSky[35].xy);
            vec4 a = textureCubeLod(s_fxCloudUpperA, local, 0.0), b = textureCubeLod(s_fxCloudUpperB, local, 0.0);
            if (fade < 1.0)
            {
                a = mix(textureCubeLod(s_fxCloudOldUpperA, old, 0.0), a, fade);
                b = mix(textureCubeLod(s_fxCloudOldUpperB, old, 0.0), b, fade);
            }
            vec4 upper = fxShadeLayer(a, b, upperLayer, u_fxSky[11].x, u_fxSky[12].x, u_fxSky[12].w, u_fxSky[10].w,
                                      local, old, fade, dir, sky);
            upperA = upper.a;
            composed = fxInFront(upper, composed);
        }
        composed = mix(behind, fxInFront(under, composed), shown);
        passed = 1.0 - shown + shown * (1.0 - under.a) * (1.0 - upperA);
    }
    passed *= 1.0 - rain.a;
    return fxInFront(rain, composed);
}
// ---- height fog over the sky ----
// The fog's optical depth along `interval` metres between two heights, the density falling by 1/e per layer above its
// base and even below it.
float fxFogIntegral(float startHeight, float endHeight, float interval, float base, float inverseLayer)
{
    float low = min(startHeight, endHeight) - base;
    float high = max(startHeight, endHeight) - base;
    float below = high <= 0.0 ? 1.0 : clamp(-low / max(high - low, 0.000001), 0.0, 1.0);
    float x = max(high - max(low, 0.0), 0.0) * inverseLayer;
    float average = x < 0.01 ? 1.0 - x * 0.5 + x * x / 6.0 : (1.0 - exp(-x)) / x;
    return interval * (below + (1.0 - below) * exp(-max(low, 0.0) * inverseLayer) * average);
}

void main()
{
    vec3 dir = normalize(v_wpos);
    vec3 dx = dFdx(dir);
    vec3 dy = dFdy(dir);
    float day = u_fxSky[0].w;
    vec4 atmosphere = fxSkyAtmosphere(dir);
    vec3 sky = fxSkyLook(atmosphere.rgb, dir);

    if (dir.y > 0.0)
    {
        float stars = day < 1.0 ? fxStars(dir, dx, dy) * (1.0 - day) : 0.0;
        sky += vec3_splat(stars);

        vec3 sun = u_fxSky[0].xyz;
        float sunSize = u_fxSky[4].w;
        float sunShown = smoothstep(-0.04, 0.03, sun.y);
        vec2 uv = fxDiscUv(dir, sun, max(sunSize, 1e-6));
        if (sunShown > 0.0 && sunSize > 0.0 && all(greaterThanEqual(uv, vec2_splat(0.0))) &&
            all(lessThanEqual(uv, vec2_splat(1.0))))
        {
            // The sprite turns with the camera's yaw.
            vec2 cs = u_fxSky[10].xy;
            vec2 gradX = fxTurn(fxDiscUv(dir + dx, sun, sunSize) - uv, cs);
            vec2 gradY = fxTurn(fxDiscUv(dir + dy, sun, sunSize) - uv, cs);
            uv = fxTurn(uv - 0.5, cs) + 0.5;
            // Its light warms towards orange as it sets.
            vec3 tint = mix(u_fxSky[4].rgb, vec3(1.0, 0.52, 0.22), 0.65 - 0.65 * smoothstep(0.02, 0.22, sun.y));
            vec4 disc = texture2DGrad(s_fxSunDisc, uv, gradX, gradY);
            sky += (disc.rgb * tint - vec3_splat(stars * disc.a)) * sunShown;
        }

        vec3 moon = u_fxSky[1].xyz;
        float moonSize = u_fxSky[5].w;
        float moonUp = smoothstep(-0.04, 0.03, moon.y);
        uv = fxDiscUv(dir, moon, max(moonSize, 1e-6));
        if (moonUp > 0.0 && moonSize > 0.0 && all(greaterThanEqual(uv, vec2_splat(0.0))) &&
            all(lessThanEqual(uv, vec2_splat(1.0))))
        {
            vec4 disc = texture2DGrad(s_fxMoonDisc, uv, fxDiscUv(dir + dx, moon, moonSize) - uv,
                                      fxDiscUv(dir + dy, moon, moonSize) - uv);
            sky += (disc.rgb * mix(1.0, 0.25, day) - vec3_splat(stars * disc.a)) * moonUp;
        }
        // The moon's halo, dimmed by the air between it and the eye.
        float align = max(dot(dir, moon), 0.0);
        sky += u_fxSky[5].rgb *
               (10.0 * pow(align, 10000.0) * (1.0 - smoothstep(-0.05, 0.2, moon.y)) + pow(align, 3500.0)) *
               exp(-0.5 * atmosphere.a) * 0.005 * moonUp * (1.0 - day);
    }

    float passed;
    sky = fxClouds(sky, atmosphere.rgb, dir, passed);

    // The haze band at the horizon, in the atmosphere's colour a little above it or in its own.
    vec4 haze = u_fxSky[6];
    if (haze.x > 0.0)
    {
        float t = clamp((1.0 - abs(dir.y) * haze.y) * haze.z, 0.0, 1.0);
        // Its colour round the horizon (fx::SkyState::haze: the sky's a little above the horizon under the rain
        // clouds, tinted, or its own), between the two nearest azimuths.
        float at = atan2(dir.z, dir.x) * (8.0 / 6.2831853);
        at = at < 0.0 ? at + 8.0 : at;
        float k = min(floor(at), 7.0);
        int i = int(k);
        vec3 colour = mix(u_fxSky[23 + i].rgb, u_fxSky[23 + (i + 1) - 8 * ((i + 1) / 8)].rgb, at - k);
        sky = mix(sky, colour, haze.x * t * t * (3.0 - 2.0 * t));
    }

    // The height fog between the eye and the sky's distance.
    vec4 fog = u_fxSky[7];
    vec4 reach = u_fxSky[8];
    if (fog.x > 0.0 && fog.w > 0.0 && reach.y > reach.x)
    {
        float depth = fog.x * fxFogIntegral(reach.z + dir.y * reach.x, reach.z + dir.y * reach.y, reach.y - reach.x,
                                            fog.y, fog.z);
        sky = mix(sky, u_fxSky[9].rgb + u_fxSky[31].rgb, min(1.0 - exp(-depth), fog.w));
    }

    // Alpha: what the clouds let through here of the clear sky, its disc and its halo (the sun shafts' source,
    // fs_fx_shaft_mask.sc).
    gl_FragColor = vec4(fxEncode(fxSceneCompress(max(sky, vec3_splat(0.0)) * u_fxSky[1].w)), clamp(passed, 0.0, 1.0));
}
