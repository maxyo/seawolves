$input v_uv
// Scene (+ bloom, + sun shafts) -> tone curve -> colour grade -> lamp glows. Variants: FX_BLOOM, FX_TONEMAP; FX_ACES: the table is a
// game's ACES camera (color_lut.hpp AcesCamera), indexed by the log2 of the scene's light.
#include "fx_common.sh"
#include "fx_tonemap.sh"

SAMPLER2D(s_fxScene, 0);
SAMPLER2D(s_fxBloomTex, 1);
SAMPLER3D(s_fxLut, 2);
SAMPLER2D(s_fxShaftTex, 3); // the sun shafts (post_chain.cpp SubmitShafts): the root of an eighth of their light
SAMPLER2D(s_fxGlowTex, 4);  // the lamps' glows (halos.hpp): linear light of the shown picture
uniform vec4 u_fxGlow;      // x: 1 with glows in the frame
uniform vec4 u_fxShaftColor;
uniform vec4 u_fxTone; // x: exposure * mid-grey bias, y: curve strength (FX_ACES: the share the bloom replaces), z: bloom
                       // intensity, w: exposure
uniform vec4 u_fxLut;  // x: (N - 1) / N, y: 0.5 / N, z: log2 of the ACES table's darkest light, w: 1 / its stops
uniform vec4 u_fxDither; // x: amplitude (0 = off), y: noise seed (changes every frame)

void main()
{
    vec3 c = texture2D(s_fxScene, v_uv).rgb;
    float shaft = texture2D(s_fxShaftTex, v_uv).r;
    vec3 shaft_light = u_fxShaftColor.rgb * (shaft * shaft * 8.0);
#ifdef FX_ACES
    vec3 light = fxExpandCamera(fxDecode(c));
    // The shafts' light is made for the tone curve's range: what it adds there.
    vec3 toned = fxCompressHdr(light);
    light += fxExpandLdr(toned + shaft_light) - fxExpandLdr(toned);
#ifdef FX_BLOOM
    light = light * (1.0 - u_fxTone.y) + fxBloomDecode(texture2D(s_fxBloomTex, v_uv).rgb) * u_fxTone.z;
#endif
    c = clamp((log2(max(light * u_fxTone.x, vec3_splat(1e-10))) - vec3_splat(u_fxLut.z)) * u_fxLut.w, 0.0, 1.0);
#elif defined(FX_BLOOM) || defined(FX_TONEMAP)
    vec3 lin = fxDecode(c) + shaft_light;
    vec3 bloom = vec3_splat(0.0);
#ifdef FX_BLOOM
    bloom = fxBloomDecode(texture2D(s_fxBloomTex, v_uv).rgb) * u_fxTone.z;
#endif
    c = fxEncode(lin * u_fxTone.w + bloom);
#ifdef FX_TONEMAP
    vec3 film = fxToneLuma((fxExpandLdr(lin) + bloom) * u_fxTone.x);
    // The curve's toe would deepen the darkest tones (night scenes on a phone in daylight): fade the curve in
    // over the shadows, so it shapes mid-tones and highlights only.
    c = mix(c, fxEncode(film), u_fxTone.y * clamp(fxLuma(lin) * (1.0 / FX_TONE_SHADOW_END), 0.0, 1.0));
#endif
#endif
    c = texture3D(s_fxLut, c * u_fxLut.x + vec3_splat(u_fxLut.y)).rgb;
    // The glows lie over the picture as the display shows it, in its linear light, as a screen: over the dark a glow is
    // as bright as its number, near white it gives way and keeps its hue.
    if (u_fxGlow.x > 0.5)
    {
        vec3 glow = texture2D(s_fxGlowTex, v_uv).rgb;
        if (max(glow.r, max(glow.g, glow.b)) > 0.0)
        {
            vec3 shown = fxSrgbDecode(c);
            c = fxSrgbEncode(clamp(shown + glow - shown * glow, 0.0, 1.0));
        }
    }
    // Dither: keeps smooth gradients free of banding.
    c += vec3_splat((fxNoise(gl_FragCoord.xy + vec2_splat(u_fxDither.y)) - 0.5) * u_fxDither.x);
    gl_FragColor = vec4(c, 1.0);
}
