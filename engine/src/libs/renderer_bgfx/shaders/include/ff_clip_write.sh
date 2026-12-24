// What the ground's clip keeps of a ground (src/effects/terrain_clip.hpp). Target 0: its colour as drawn (light, written in
// the targets' gamma 2) and roughness; target 1: its normal's x, z and its height above the clip's base in 16 bits (B
// high, A low byte; 0: no ground); target 2: its occlusion. The ground's normal maps are not kept: a texel of the clip
// is coarser than their detail. A macro: the targets are named in main() only.
#ifndef FF_CLIP_WRITE_SH
#define FF_CLIP_WRITE_SH
vec4 ffClipShape(vec3 normal, float height01)
{
    vec3 n = normalize(dot(normal, normal) > 1e-8 ? normal : vec3(0.0, 1.0, 0.0));
    float height = floor(clamp(height01, 0.0, 1.0) * 65534.0 + 0.5) + 1.0;
    float high = floor(height / 256.0);
    return vec4(n.xz * 0.5 + 0.5, high / 255.0, (height - high * 256.0) / 255.0);
}
#define ffClipWrite(colour, roughness, occlusion, normal, height01) \
    gl_FragData[0] = vec4(fxEncode(colour), roughness); \
    gl_FragData[1] = ffClipShape(normal, height01); \
    gl_FragData[2] = vec4(clamp(occlusion, 0.0, 1.0), 0.0, 0.0, 0.0)
#endif
