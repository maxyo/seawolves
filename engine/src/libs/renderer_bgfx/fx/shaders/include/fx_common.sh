// Conventions shared by every fx shader.
//   * Render targets hold gamma-encoded LDR colour, exactly like the legacy
//     fixed-function pipeline they are mixed with. The package uses gamma 2.0
//     (square / square root): cheap and exactly invertible.
//   * World space is the engine's: y up, metres.
#ifndef FX_COMMON_SH
#define FX_COMMON_SH
#include <bgfx_shader.sh>

vec3 fxDecode(vec3 c)
{
    return c * c;
}

vec3 fxEncode(vec3 c)
{
    return sqrt(clamp(c, 0.0, 1.0));
}

// A colour texture's texel as light: Caribbean Legend loads colour textures in sRGB formats (the
// hardware decodes them with the exact curve); the targets' gamma 2.0 is ours, not the textures'.
vec3 fxSrgbDecode(vec3 c)
{
    vec3 high = pow((c + 0.055) * (1.0 / 1.055), vec3_splat(2.4));
    return mix(high, c * (1.0 / 12.92), step(c, vec3_splat(0.04045)));
}

vec3 fxSrgbEncode(vec3 c)
{
    vec3 high = 1.055 * pow(max(c, vec3_splat(1e-6)), vec3_splat(1.0 / 2.4)) - 0.055;
    return mix(high, c * 12.92, step(c, vec3_splat(0.0031308)));
}

float fxLuma(vec3 c)
{
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

// Screen-space noise in 0..1 without a texture (interleaved gradient noise), for dithering.
float fxNoise(vec2 pixel)
{
    return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
}

// A value in 0..1 in two channels of an 8-bit target, to 1/65535, and back.
vec2 fxPack16(float value)
{
    float q = floor(clamp(value, 0.0, 1.0) * 65535.0 + 0.5);
    float high = floor(q / 256.0);
    return vec2(high, q - high * 256.0) / 255.0;
}

float fxUnpack16(vec2 packed)
{
    return dot(floor(packed * 255.0 + 0.5), vec2(256.0, 1.0)) / 65535.0;
}
#endif
