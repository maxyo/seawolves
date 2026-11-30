$input v_texcoord0, v_normal, v_position
// The ground's clip (src/effects/terrain_clip.hpp): what a ground draw shows from above, as light and numbers. Target 0:
// its colour as drawn (layers blended as light, times its own stage 1; written in the targets' gamma 2) and roughness;
// target 1: its normal's x, z and its height above the clip's base in 16 bits (B high, A low byte; 0: no ground);
// target 2: its occlusion. The ground's normal maps are not kept: a texel of the clip is coarser than their detail.
#include "storm_common.sh"
#include "fx_common.sh"
#include "ff_layers.sh"
#include "ff_stage1.sh"

SAMPLER2D(s_tex0, 0);                  // the base's colour (stage 0)
SAMPLER2D(s_clipMask, 1);              // a layered ground's mask (second texture coordinates)
SAMPLER2DARRAY(s_clipLayerAlbedo, 2);  // its layers' colour and rma arrays
SAMPLER2DARRAY(s_clipLayerMaterial, 3);
SAMPLER2D(s_clipMaterial, 4);          // the base's rma map
SAMPLER2D(s_clipStage1, 5);            // its stage 1 (second texture coordinates), with u_fxClip[5].x
// [0] the tiling of the base and of the layers r, g, b over the first texture coordinates (1 for a plain ground)
// [1] xyz 1 = layer r, g, b has its colour; w 1 = a layered ground
// [2] the colour's coordinates: uv * xy + zw (an atlas region)
// [3] x the alpha reference of stage 0 (0: no cut), y the roughness without a map, z 1 = the rma map is bound, w 1 / the
//     clip's height range
// [4] xyz 1 = layer r, g, b has its rma map (0 without the base's: as the material programs)
// [5] x 1 = stage 1 is its baked light (FF_STAGE1_FACTOR), y 1 = the second coordinates' u is its occlusion
uniform vec4 u_fxClip[6];

void main()
{
    vec2 frameUv = v_texcoord0.xy;
    vec2 uv = frameUv * u_fxClip[0].x;
    vec4 texel = texture2D(s_tex0, uv * u_fxClip[2].xy + u_fxClip[2].zw);
    if (u_fxClip[3].x > 0.0 && texel.a <= u_fxClip[3].x)
        discard;
    vec3 colour = fxSrgbDecode(texel.rgb);
    vec3 rma = u_fxClip[3].z > 0.5 ? texture2D(s_clipMaterial, uv).rgb : vec3(u_fxClip[3].y, 0.0, 1.0);
    if (u_fxClip[1].w > 0.5)
    {
        vec3 weight = texture2D(s_clipMask, v_texcoord0.zw).rgb;
        vec3 uvR = vec3(frameUv * u_fxClip[0].y, 0.0);
        vec3 uvG = vec3(frameUv * u_fxClip[0].z, 1.0);
        vec3 uvB = vec3(frameUv * u_fxClip[0].w, 2.0);
        colour = ffLayerBlend(vec4(colour, 0.0), ffLayerShares(weight * u_fxClip[1].xyz),
                              vec4(fxSrgbDecode(texture2DArray(s_clipLayerAlbedo, uvR).rgb), 0.0),
                              vec4(fxSrgbDecode(texture2DArray(s_clipLayerAlbedo, uvG).rgb), 0.0),
                              vec4(fxSrgbDecode(texture2DArray(s_clipLayerAlbedo, uvB).rgb), 0.0)).rgb;
        rma = ffLayerBlend(vec4(rma, 0.0), ffLayerShares(weight * u_fxClip[4].xyz),
                           texture2DArray(s_clipLayerMaterial, uvR), texture2DArray(s_clipLayerMaterial, uvG),
                           texture2DArray(s_clipLayerMaterial, uvB)).rgb;
    }
    // As the material programs draw it: the ground's stage 1 darkens its colour (Basse-Terre's by half), so an object
    // that takes it is not brighter than the ground beside it; the occlusion lights it the same way.
    if (u_fxClip[5].x > 0.5)
        colour *= fxSrgbDecode(texture2D(s_clipStage1, v_texcoord0.zw).rgb) * FF_STAGE1_FACTOR;
    float occlusion = u_fxClip[3].z > 0.5 ? rma.b : 1.0;
    if (u_fxClip[5].y > 0.5)
        occlusion *= v_texcoord0.z;
    vec3 n = normalize(dot(v_normal.xyz, v_normal.xyz) > 1e-8 ? v_normal.xyz : vec3(0.0, 1.0, 0.0));
    float height = floor(clamp(v_position.y * u_fxClip[3].w, 0.0, 1.0) * 65534.0 + 0.5) + 1.0;
    float high = floor(height / 256.0);
    gl_FragData[0] = vec4(fxEncode(colour), rma.r);
    gl_FragData[1] = vec4(n.xz * 0.5 + 0.5, high / 255.0, (height - high * 256.0) / 255.0);
    gl_FragData[2] = vec4(clamp(occlusion, 0.0, 1.0), 0.0, 0.0, 0.0);
}
