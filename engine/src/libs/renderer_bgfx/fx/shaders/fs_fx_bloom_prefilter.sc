$input v_uv
// Bright pass + first downsample (to 1/2 or 1/4 resolution). FX_GAME_BLOOM: a game's bright pass on the scene's light
// (PostChain::Frame::game_bloom).
#include "fx_common.sh"
#include "fx_tonemap.sh"

SAMPLER2D(s_fxScene, 0);
uniform vec4 u_fxBloom; // xy: tap offset in uv, z: threshold, w: knee width below the threshold

vec3 tap(vec2 uv)
{
    return fxDecode(texture2D(s_fxScene, uv).rgb);
}

void main()
{
    vec2 o = u_fxBloom.xy;
    vec3 c = 0.25 * (tap(v_uv + vec2(-o.x, -o.y)) + tap(v_uv + vec2(o.x, -o.y)) + tap(v_uv + vec2(-o.x, o.y)) + tap(v_uv + o));
#ifdef FX_GAME_BLOOM
    // The soft-knee threshold on the brightest channel: a quadratic over 2 * knee about the threshold, linear above it
    // (the quadratic threshold of Unity's open post-processing stack v2, Bloom).
    c = fxExpandCamera(c);
    float brightest = max(c.r, max(c.g, c.b));
    float knee = u_fxBloom.w;
    float into = clamp(brightest - u_fxBloom.z + knee, 0.0, 2.0 * knee);
    float kept = max(into * into / (4.0 * knee + 0.00004), brightest - u_fxBloom.z);
    gl_FragColor = vec4(fxBloomEncode(c * (kept / max(brightest, 0.00001))), 1.0);
#else
    // Soft-knee threshold on the brightest channel of the scene's own (LDR) colour, so saturated lights
    // (lanterns, a low sun) glow as readily as white ones.
    float l = max(c.r, max(c.g, c.b));
    float start = u_fxBloom.z - u_fxBloom.w;
    float w = clamp((l - start) / (1.0 - start), 0.0, 1.0);
    w *= w;
    // The glow stays LDR also under the tone curve: white walls, sails or the sea seen from below glow as white, not
    // as three times white (a halo around every bright surface, far brighter than the game's highlights).
    gl_FragColor = vec4(fxBloomEncode(c * w), 1.0);
#endif
}
