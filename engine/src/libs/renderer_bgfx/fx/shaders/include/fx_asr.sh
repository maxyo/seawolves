// Arm ASR (Accuracy Super Resolution 25.06, the FSR 2 algorithm; Copyright (c) 2023 Advanced Micro Devices, Inc.,
// Copyright (c) 2024-2025 Arm Limited; MIT, see ../../THIRD_PARTY.md), fetched at the pin in ../../CMakeLists.txt, in
// the bgfx shader dialect: its passes' headers (include/gpu/fsr2) read their inputs and write their outputs through the
// functions below, which a host engine provides ("tight integration"). Every pass shader defines the FSR2_BIND_*
// names of what it reads and writes (the register of each), then includes this file and the pass's headers.
// Precision: the 32-bit path (no FFXM_HALF), highp as every shader of the engine. Gathers are four texel fetches.
// Constants: the upscaler's per-frame block as vec4 uniforms (temporal_upscale.cpp fills them); integers are exact
// floats.
#ifndef FX_ASR_SH
#define FX_ASR_SH

#define FFXM_GPU 1
#define FFXM_HALF 0
#if BGFX_SHADER_LANGUAGE_GLSL
#define FFXM_GLSL 1
#else
#define FFXM_HLSL 1
#endif
#define FFXM_FSR2_OPTION_HDR_COLOR_INPUT 0
#define FFXM_FSR2_OPTION_LOW_RESOLUTION_MOTION_VECTORS 1
#define FFXM_FSR2_OPTION_JITTERED_MOTION_VECTORS 0
#define FFXM_FSR2_OPTION_INVERTED_DEPTH 0
#define FFXM_FSR2_OPTION_APPLY_SHARPENING 0
#define FFXM_SHADER_PLATFORM_GLES_3_2 0
#include "fsr2/ffxm_fsr2_resources.h"
// Names bgfx_shader.sh defines already: the core's own functions of those names take others.
#if BGFX_SHADER_LANGUAGE_GLSL
#define rcp ffxm_rcp
#elif BGFX_SHADER_LANGUAGE_METAL
#define packHalf2x16 ffxm_packHalf2x16
#define unpackHalf2x16 ffxm_unpackHalf2x16
#endif
#include "ffxm_core.h"

// The passes written for 16-bit arithmetic name 16-bit types; on the 32-bit path they are the 32-bit ones.
#if BGFX_SHADER_LANGUAGE_GLSL
#define FfxFloat16 float
#define FfxFloat16x2 vec2
#define FfxFloat16x3 vec3
#define FfxFloat16x4 vec4
#define FfxUInt16 uint
#define FfxUInt16x2 uvec2
#define FfxInt16 int
#define FfxInt16x2 ivec2
#else
typedef float FfxFloat16;
typedef float2 FfxFloat16x2;
typedef float3 FfxFloat16x3;
typedef float4 FfxFloat16x4;
typedef uint FfxUInt16;
typedef uint2 FfxUInt16x2;
typedef int FfxInt16;
typedef int2 FfxInt16x2;
#endif

// [0] render size, the largest render size; [1] display size, the input colour's texture size; [2] the luminance
// mip's size, its level, the frame index; [3] device to view depth; [4] jitter (pixels), motion vector scale;
// [5] downscale factor, motion vector jitter cancellation; [6] pre-exposure, previous pre-exposure, tan(fov x / 2),
// the jitter sequence's length; [7] delta time (s), dynamic resolution change factor, view space to metres.
uniform vec4 u_fxAsr[8];

FfxInt32x2 RenderSize()
{
    return FfxInt32x2(u_fxAsr[0].xy);
}
FfxInt32x2 MaxRenderSize()
{
    return FfxInt32x2(u_fxAsr[0].zw);
}
FfxInt32x2 DisplaySize()
{
    return FfxInt32x2(u_fxAsr[1].xy);
}
FfxInt32x2 InputColorResourceDimensions()
{
    return FfxInt32x2(u_fxAsr[1].zw);
}
FfxInt32x2 LumaMipDimensions()
{
    return FfxInt32x2(u_fxAsr[2].xy);
}
FfxInt32 LumaMipLevelToUse()
{
    return FfxInt32(u_fxAsr[2].z);
}
FfxInt32 FrameIndex()
{
    return FfxInt32(u_fxAsr[2].w);
}
FfxFloat32x4 DeviceToViewSpaceTransformFactors()
{
    return u_fxAsr[3];
}
FfxFloat32x2 Jitter()
{
    return u_fxAsr[4].xy;
}
FfxFloat32x2 MotionVectorScale()
{
    return u_fxAsr[4].zw;
}
FfxFloat32x2 DownscaleFactor()
{
    return u_fxAsr[5].xy;
}
FfxFloat32x2 MotionVectorJitterCancellation()
{
    return u_fxAsr[5].zw;
}
FfxFloat32 PreExposure()
{
    return u_fxAsr[6].x;
}
FfxFloat32 PreviousFramePreExposure()
{
    return u_fxAsr[6].y;
}
FfxFloat32 TanHalfFoV()
{
    return u_fxAsr[6].z;
}
FfxFloat32 JitterSequenceLength()
{
    return u_fxAsr[6].w;
}
FfxFloat32 DeltaTime()
{
    return u_fxAsr[7].x;
}
FfxFloat32 DynamicResChangeFactor()
{
    return u_fxAsr[7].y;
}
FfxFloat32 ViewSpaceToMetersFactor()
{
    return u_fxAsr[7].z;
}

#if defined(FSR2_BIND_CB_SPD)
// mips, work groups, work group offset; render size.
uniform vec4 u_fxAsrSpd[2];
FfxUInt32 MipCount()
{
    return FfxUInt32(u_fxAsrSpd[0].x);
}
FfxUInt32 NumWorkGroups()
{
    return FfxUInt32(u_fxAsrSpd[0].y);
}
FfxUInt32x2 WorkGroupOffset()
{
    return FfxUInt32x2(u_fxAsrSpd[0].zw);
}
FfxUInt32x2 SPD_RenderSize()
{
    return FfxUInt32x2(u_fxAsrSpd[1].xy);
}
#endif

// The 2x2 texels a gather at `uv` reads, as textureGather orders them: x (-, +), y (+, +), z (+, -), w (-, -) around
// the corner nearest `uv`, clamped to the texture as a clamped sampler would. The position is snapped to 1/256 of a
// texel first, as a sampler's fixed-point coordinates are: the passes gather at texel corners they compute in uv (a
// display pixel's centre falls on one at 1.5x and 2x), where the float error of uv * size alone would pick the row
// or column before the one their direct fetches around the same point read.
#define FX_ASR_GATHER_BASE(uv, size) FfxInt32x2(floor(round(((uv) * FfxFloat32x2(size) - 0.5) * 256.0) / 256.0))
#define FX_ASR_TEXEL(tex, p, size) texelFetch(tex, clamp(p, FfxInt32x2(0, 0), (size) - FfxInt32x2(1, 1)), 0)

// Image atomics where bgfx has no wrapper of its own.
#if BGFX_SHADER_LANGUAGE_GLSL
#define FX_ASR_ATOMIC_MIN(image, p, value) imageAtomicMin(image, p, value)
#define FX_ASR_ATOMIC_ADD(image, p, value, original) original = imageAtomicAdd(image, p, value)
#else
#define FX_ASR_ATOMIC_MIN(image, p, value) InterlockedMin(image[p], value)
#define FX_ASR_ATOMIC_ADD(image, p, value, original) InterlockedAdd(image[p], value, original)
#endif

// ---- inputs (render size) ----
#if defined(FSR2_BIND_SRV_INPUT_COLOR)
SAMPLER2D(r_input_color_jittered, FSR2_BIND_SRV_INPUT_COLOR);
FfxFloat32x3 LoadInputColor(FfxInt32x2 iPxPos)
{
    return texelFetch(r_input_color_jittered, iPxPos, 0).rgb;
}
FfxFloat32x3 SampleInputColor(FfxFloat32x2 fUV)
{
    return texture2DLod(r_input_color_jittered, fUV, 0.0).rgb;
}
void GatherInputColorRGBQuad(FfxFloat32x2 fUV, FFXM_PARAMETER_INOUT FfxFloat32x3 col00,
                             FFXM_PARAMETER_INOUT FfxFloat32x3 col10, FFXM_PARAMETER_INOUT FfxFloat32x3 col01,
                             FFXM_PARAMETER_INOUT FfxFloat32x3 col11)
{
    FfxInt32x2 size = InputColorResourceDimensions();
    FfxInt32x2 p = FX_ASR_GATHER_BASE(fUV, size);
    col01 = FX_ASR_TEXEL(r_input_color_jittered, p + FfxInt32x2(0, 1), size).rgb;
    col11 = FX_ASR_TEXEL(r_input_color_jittered, p + FfxInt32x2(1, 1), size).rgb;
    col10 = FX_ASR_TEXEL(r_input_color_jittered, p + FfxInt32x2(1, 0), size).rgb;
    col00 = FX_ASR_TEXEL(r_input_color_jittered, p, size).rgb;
}
#endif

#if defined(FSR2_BIND_SRV_INPUT_DEPTH)
SAMPLER2D(r_input_depth, FSR2_BIND_SRV_INPUT_DEPTH);
FfxFloat32 LoadInputDepth(FfxInt32x2 iPxPos)
{
    return texelFetch(r_input_depth, iPxPos, 0).r;
}
FfxFloat32 LoadSceneDepth(FfxInt32x2 iPxInput)
{
    return texelFetch(r_input_depth, iPxInput, 0).r;
}
#endif

#if defined(FSR2_BIND_SRV_INPUT_MOTION_VECTORS)
SAMPLER2D(r_input_motion_vectors, FSR2_BIND_SRV_INPUT_MOTION_VECTORS);
FfxFloat32x2 LoadInputMotionVector(FfxInt32x2 iPxDilatedMotionVectorPos)
{
    return texelFetch(r_input_motion_vectors, iPxDilatedMotionVectorPos, 0).xy * MotionVectorScale();
}
void GatherInputMotionVectorRGQuad(FfxFloat32x2 fUV, FFXM_PARAMETER_INOUT FfxFloat32x2 col00,
                                   FFXM_PARAMETER_INOUT FfxFloat32x2 col10, FFXM_PARAMETER_INOUT FfxFloat32x2 col01,
                                   FFXM_PARAMETER_INOUT FfxFloat32x2 col11)
{
    FfxInt32x2 size = RenderSize();
    FfxInt32x2 p = FX_ASR_GATHER_BASE(fUV, size);
    col01 = FX_ASR_TEXEL(r_input_motion_vectors, p + FfxInt32x2(0, 1), size).xy * MotionVectorScale();
    col11 = FX_ASR_TEXEL(r_input_motion_vectors, p + FfxInt32x2(1, 1), size).xy * MotionVectorScale();
    col10 = FX_ASR_TEXEL(r_input_motion_vectors, p + FfxInt32x2(1, 0), size).xy * MotionVectorScale();
    col00 = FX_ASR_TEXEL(r_input_motion_vectors, p, size).xy * MotionVectorScale();
}
#endif

// The input exposure: none is given (the picture is exposed already), so 1.
FfxFloat32 Exposure()
{
    return 1.0;
}

#if defined(FSR2_BIND_SRV_REACTIVE_MASK)
// No reactive mask is given: none of the picture is reactive.
FfxFloat32 LoadReactiveMask(FfxInt32x2 iPxPos)
{
    return 0.0;
}
void GatherReactiveRQuad(FfxFloat32x2 fUV, FFXM_PARAMETER_INOUT FfxFloat32 col00, FFXM_PARAMETER_INOUT FfxFloat32 col10,
                         FFXM_PARAMETER_INOUT FfxFloat32 col01, FFXM_PARAMETER_INOUT FfxFloat32 col11)
{
    col00 = col10 = col01 = col11 = 0.0;
}
#endif
#if defined(FSR2_BIND_SRV_TRANSPARENCY_AND_COMPOSITION_MASK)
FfxFloat32 LoadTransparencyAndCompositionMask(FfxUInt32x2 iPxPos)
{
    return 0.0;
}
void GatherTransparencyAndCompositionMaskRQuad(FfxFloat32x2 fUV, FFXM_PARAMETER_INOUT FfxFloat32 col00,
                                               FFXM_PARAMETER_INOUT FfxFloat32 col10,
                                               FFXM_PARAMETER_INOUT FfxFloat32 col01,
                                               FFXM_PARAMETER_INOUT FfxFloat32 col11)
{
    col00 = col10 = col01 = col11 = 0.0;
}
#endif

// ---- the upscaler's own targets ----
#if defined(FSR2_BIND_SRV_PREPARED_INPUT_COLOR)
SAMPLER2D(r_prepared_input_color, FSR2_BIND_SRV_PREPARED_INPUT_COLOR);
FfxFloat32x3 LoadPreparedInputColor(FfxInt32x2 iPxPos)
{
    return texelFetch(r_prepared_input_color, iPxPos, 0).xyz;
}
void GatherPreparedInputColorRGBQuad(FfxFloat32x2 fUV, FFXM_PARAMETER_INOUT FfxFloat32x3 col00,
                                     FFXM_PARAMETER_INOUT FfxFloat32x3 col10, FFXM_PARAMETER_INOUT FfxFloat32x3 col01,
                                     FFXM_PARAMETER_INOUT FfxFloat32x3 col11)
{
    FfxInt32x2 size = RenderSize();
    FfxInt32x2 p = FX_ASR_GATHER_BASE(fUV, size);
    col01 = FX_ASR_TEXEL(r_prepared_input_color, p + FfxInt32x2(0, 1), size).xyz;
    col11 = FX_ASR_TEXEL(r_prepared_input_color, p + FfxInt32x2(1, 1), size).xyz;
    col10 = FX_ASR_TEXEL(r_prepared_input_color, p + FfxInt32x2(1, 0), size).xyz;
    col00 = FX_ASR_TEXEL(r_prepared_input_color, p, size).xyz;
}
FfxFloat32 SampleDepthClip(FfxFloat32x2 fUV)
{
    return texture2DLod(r_prepared_input_color, fUV, 0.0).w;
}
#endif

#if defined(FSR2_BIND_SRV_INTERNAL_UPSCALED)
SAMPLER2D(r_internal_upscaled_color, FSR2_BIND_SRV_INTERNAL_UPSCALED);
FfxFloat32x4 LoadHistory(FfxInt32x2 iPxHistory)
{
    return texelFetch(r_internal_upscaled_color, iPxHistory, 0);
}
FfxFloat32x4 SampleUpscaledHistory(FfxFloat32x2 fUV)
{
    return texture2DLod(r_internal_upscaled_color, fUV, 0.0);
}
void GatherHistoryColorRGBQuad(FfxFloat32x2 fUV, FFXM_PARAMETER_INOUT FfxFloat32x4 col00,
                               FFXM_PARAMETER_INOUT FfxFloat32x4 col10, FFXM_PARAMETER_INOUT FfxFloat32x4 col01,
                               FFXM_PARAMETER_INOUT FfxFloat32x4 col11)
{
    FfxInt32x2 size = DisplaySize();
    FfxInt32x2 p = FX_ASR_GATHER_BASE(fUV, size);
    col01 = FfxFloat32x4(FX_ASR_TEXEL(r_internal_upscaled_color, p + FfxInt32x2(0, 1), size).rgb, 0.0);
    col11 = FfxFloat32x4(FX_ASR_TEXEL(r_internal_upscaled_color, p + FfxInt32x2(1, 1), size).rgb, 0.0);
    col10 = FfxFloat32x4(FX_ASR_TEXEL(r_internal_upscaled_color, p + FfxInt32x2(1, 0), size).rgb, 0.0);
    col00 = FfxFloat32x4(FX_ASR_TEXEL(r_internal_upscaled_color, p, size).rgb, 0.0);
}
#endif

#if defined(FSR2_BIND_SRV_LUMA_HISTORY)
SAMPLER2D(r_luma_history, FSR2_BIND_SRV_LUMA_HISTORY);
FfxFloat32x4 SampleLumaHistory(FfxFloat32x2 fUV)
{
    return texture2DLod(r_luma_history, fUV, 0.0);
}
#endif

#if defined(FSR2_BIND_SRV_LOCK_STATUS)
SAMPLER2D(r_lock_status, FSR2_BIND_SRV_LOCK_STATUS);
FfxFloat32x2 LoadLockStatus(FfxInt32x2 iPxPos)
{
    return texelFetch(r_lock_status, iPxPos, 0).rg;
}
FfxFloat32x2 SampleLockStatus(FfxFloat32x2 fUV)
{
    return texture2DLod(r_lock_status, fUV, 0.0).rg;
}
#endif

#if defined(FSR2_BIND_SRV_LOCK_INPUT_LUMA)
SAMPLER2D(r_lock_input_luma, FSR2_BIND_SRV_LOCK_INPUT_LUMA);
FfxFloat32 LoadLockInputLuma(FfxInt32x2 iPxPos)
{
    return texelFetch(r_lock_input_luma, iPxPos, 0).r;
}
void GatherLockInputLumaRQuad(FfxFloat32x2 fUV, FFXM_PARAMETER_INOUT FfxFloat32 col00, FFXM_PARAMETER_INOUT FfxFloat32 col10,
                              FFXM_PARAMETER_INOUT FfxFloat32 col01, FFXM_PARAMETER_INOUT FfxFloat32 col11)
{
    FfxInt32x2 size = RenderSize();
    FfxInt32x2 p = FX_ASR_GATHER_BASE(fUV, size);
    col01 = FX_ASR_TEXEL(r_lock_input_luma, p + FfxInt32x2(0, 1), size).r;
    col11 = FX_ASR_TEXEL(r_lock_input_luma, p + FfxInt32x2(1, 1), size).r;
    col10 = FX_ASR_TEXEL(r_lock_input_luma, p + FfxInt32x2(1, 0), size).r;
    col00 = FX_ASR_TEXEL(r_lock_input_luma, p, size).r;
}
#endif

#if defined(FSR2_BIND_SRV_DILATED_MOTION_VECTORS)
SAMPLER2D(r_dilated_motion_vectors, FSR2_BIND_SRV_DILATED_MOTION_VECTORS);
FfxFloat32x2 LoadDilatedMotionVector(FfxInt32x2 iPxInput)
{
    return texelFetch(r_dilated_motion_vectors, iPxInput, 0).rg;
}
FfxFloat32x2 SampleDilatedMotionVector(FfxFloat32x2 fUV)
{
    return texture2DLod(r_dilated_motion_vectors, fUV, 0.0).rg;
}
#endif

#if defined(FSR2_BIND_SRV_PREVIOUS_DILATED_MOTION_VECTORS)
SAMPLER2D(r_previous_dilated_motion_vectors, FSR2_BIND_SRV_PREVIOUS_DILATED_MOTION_VECTORS);
FfxFloat32x2 LoadPreviousDilatedMotionVector(FfxInt32x2 iPxInput)
{
    return texelFetch(r_previous_dilated_motion_vectors, iPxInput, 0).rg;
}
FfxFloat32x2 SamplePreviousDilatedMotionVector(FfxFloat32x2 fUV)
{
    return texture2DLod(r_previous_dilated_motion_vectors, fUV, 0.0).rg;
}
#endif

#if defined(FSR2_BIND_SRV_DILATED_DEPTH)
SAMPLER2D(r_dilatedDepth, FSR2_BIND_SRV_DILATED_DEPTH);
FfxFloat32 LoadDilatedDepth(FfxInt32x2 iPxInput)
{
    return texelFetch(r_dilatedDepth, iPxInput, 0).r;
}
void GatherDilatedDepthRQuad(FfxFloat32x2 fUV, FFXM_PARAMETER_INOUT FfxFloat32 dd00, FFXM_PARAMETER_INOUT FfxFloat32 dd10,
                             FFXM_PARAMETER_INOUT FfxFloat32 dd01, FFXM_PARAMETER_INOUT FfxFloat32 dd11)
{
    FfxInt32x2 size = RenderSize();
    FfxInt32x2 p = FX_ASR_GATHER_BASE(fUV, size);
    dd01 = FX_ASR_TEXEL(r_dilatedDepth, p + FfxInt32x2(0, 1), size).r;
    dd11 = FX_ASR_TEXEL(r_dilatedDepth, p + FfxInt32x2(1, 1), size).r;
    dd10 = FX_ASR_TEXEL(r_dilatedDepth, p + FfxInt32x2(1, 0), size).r;
    dd00 = FX_ASR_TEXEL(r_dilatedDepth, p, size).r;
}
#endif

#if defined(FSR2_BIND_SRV_DILATED_REACTIVE_MASKS)
SAMPLER2D(r_dilated_reactive_masks, FSR2_BIND_SRV_DILATED_REACTIVE_MASKS);
FfxFloat32x2 SampleDilatedReactiveMasks(FfxFloat32x2 fUV)
{
    return texture2DLod(r_dilated_reactive_masks, fUV, 0.0).rg;
}
FfxFloat32x2 LoadDilatedReactiveMasks(FFXM_PARAMETER_IN FfxInt32x2 iPxPos)
{
    return texelFetch(r_dilated_reactive_masks, iPxPos, 0).rg;
}
#endif

#if defined(FSR2_BIND_SRV_TEMPORAL_REACTIVE)
FfxFloat32 SampleTemporalReactive(FfxFloat32x2 fUV)
{
    return 0.0; // the quality preset keeps no separate temporal reactivity
}
#endif

#if defined(FSR2_BIND_SRV_SCENE_LUMINANCE_MIPS)
SAMPLER2D(r_imgMips, FSR2_BIND_SRV_SCENE_LUMINANCE_MIPS);
FfxFloat32 LoadMipLuma(FfxInt32x2 iPxPos, FfxInt32 mipLevel)
{
    return texelFetch(r_imgMips, iPxPos, mipLevel).r;
}
FfxFloat32 SampleMipLuma(FfxFloat32x2 fUV, FfxInt32 mipLevel)
{
    return texture2DLod(r_imgMips, fUV, FfxFloat32(mipLevel)).r;
}
#endif

#if defined(FSR2_BIND_SRV_AUTO_EXPOSURE)
SAMPLER2D(r_auto_exposure, FSR2_BIND_SRV_AUTO_EXPOSURE);
FfxFloat32 AutoExposure()
{
    FfxFloat32 exposure = texelFetch(r_auto_exposure, FfxInt32x2(0, 0), 0).x;
    return exposure == 0.0 ? 1.0 : exposure;
}
#endif

#if defined(FSR2_BIND_SRV_LANCZOS_LUT)
SAMPLER2D(r_lanczos_lut, FSR2_BIND_SRV_LANCZOS_LUT);
#endif
FfxFloat32 SampleLanczos2Weight(FfxFloat32 x)
{
#if defined(FSR2_BIND_SRV_LANCZOS_LUT)
    return texture2DLod(r_lanczos_lut, FfxFloat32x2(x / 2.0, 0.5), 0.0).x;
#else
    return 0.0;
#endif
}

#if defined(FSR2_BIND_SRV_UPSCALE_MAXIMUM_BIAS_LUT)
SAMPLER2D(r_upsample_maximum_bias_lut, FSR2_BIND_SRV_UPSCALE_MAXIMUM_BIAS_LUT);
FfxFloat32 SampleUpsampleMaximumBias(FfxFloat32x2 uv)
{
    // Stored as a SNORM: twice the texel is the bias.
    return 2.0 * texture2DLod(r_upsample_maximum_bias_lut, abs(uv) * 2.0, 0.0).r;
}
#endif

// ---- images ----
#if defined(FSR2_BIND_UAV_RECONSTRUCTED_PREV_NEAREST_DEPTH)
UIMAGE2D_RW(rw_reconstructed_previous_nearest_depth, r32ui, FSR2_BIND_UAV_RECONSTRUCTED_PREV_NEAREST_DEPTH);
#define StoreReconstructedDepth(iPxSample, fDepth)                                                                     \
    FX_ASR_ATOMIC_MIN(rw_reconstructed_previous_nearest_depth, iPxSample, floatBitsToUint(fDepth))
#define SetReconstructedDepth(iPxSample, uValue)                                                                       \
    imageStore(rw_reconstructed_previous_nearest_depth, iPxSample, uvec4(uValue, 0u, 0u, 0u))
#endif

#if defined(FSR2_BIND_SRV_RECONSTRUCTED_PREV_NEAREST_DEPTH)
UIMAGE2D_RO(r_reconstructed_previous_nearest_depth, r32ui, FSR2_BIND_SRV_RECONSTRUCTED_PREV_NEAREST_DEPTH);
FfxFloat32 LoadReconstructedPrevDepth(FfxInt32x2 iPxPos)
{
    return uintBitsToFloat(imageLoad(r_reconstructed_previous_nearest_depth, iPxPos).r);
}
void GatherReconstructedPreviousDepthRQuad(FfxFloat32x2 fUV, FFXM_PARAMETER_INOUT FfxFloat32 d00,
                                           FFXM_PARAMETER_INOUT FfxFloat32 d10, FFXM_PARAMETER_INOUT FfxFloat32 d01,
                                           FFXM_PARAMETER_INOUT FfxFloat32 d11)
{
    FfxInt32x2 last = RenderSize() - FfxInt32x2(1, 1);
    FfxInt32x2 p = FX_ASR_GATHER_BASE(fUV, RenderSize());
    d01 = uintBitsToFloat(imageLoad(r_reconstructed_previous_nearest_depth, clamp(p + FfxInt32x2(0, 1), FfxInt32x2(0, 0), last)).r);
    d11 = uintBitsToFloat(imageLoad(r_reconstructed_previous_nearest_depth, clamp(p + FfxInt32x2(1, 1), FfxInt32x2(0, 0), last)).r);
    d10 = uintBitsToFloat(imageLoad(r_reconstructed_previous_nearest_depth, clamp(p + FfxInt32x2(1, 0), FfxInt32x2(0, 0), last)).r);
    d00 = uintBitsToFloat(imageLoad(r_reconstructed_previous_nearest_depth, clamp(p, FfxInt32x2(0, 0), last)).r);
}
#endif

#if defined(FSR2_BIND_UAV_NEW_LOCKS)
IMAGE2D_RW(rw_new_locks, r32f, FSR2_BIND_UAV_NEW_LOCKS);
#define LoadRwNewLocks(iPxPos) imageLoad(rw_new_locks, iPxPos).r
#define StoreNewLocks(iPxPos, newLock) imageStore(rw_new_locks, iPxPos, vec4(newLock, 0.0, 0.0, 0.0))
#endif

#if defined(FSR2_BIND_UAV_EXPOSURE_MIP_LUMA_CHANGE)
IMAGE2D_RW(rw_img_mip_shading_change, r32f, FSR2_BIND_UAV_EXPOSURE_MIP_LUMA_CHANGE);
#endif
#if defined(FSR2_BIND_UAV_EXPOSURE_MIP_5)
IMAGE2D_RW(rw_img_mip_5, r32f, FSR2_BIND_UAV_EXPOSURE_MIP_5);
#endif
#if defined(FSR2_BIND_UAV_AUTO_EXPOSURE)
IMAGE2D_RW(rw_auto_exposure, rgba16f, FSR2_BIND_UAV_AUTO_EXPOSURE);
#endif
#if defined(FSR2_BIND_UAV_SPD_GLOBAL_ATOMIC)
UIMAGE2D_RW(rw_spd_global_atomic, r32ui, FSR2_BIND_UAV_SPD_GLOBAL_ATOMIC);
#endif

#if defined(FSR2_BIND_CB_SPD)
#define SPD_LoadExposureBuffer() imageLoad(rw_auto_exposure, FfxInt32x2(0, 0)).xy
#define SPD_SetExposureBuffer(value) imageStore(rw_auto_exposure, FfxInt32x2(0, 0), vec4(value, 0.0, 0.0))
#define SPD_LoadMipmap5(iPxPos) FfxFloat32x4(imageLoad(rw_img_mip_5, iPxPos).x, 0.0, 0.0, 0.0)
#define SPD_IncreaseAtomicCounter(spdCounter) FX_ASR_ATOMIC_ADD(rw_spd_global_atomic, FfxInt32x2(0, 0), 1u, spdCounter)
#define SPD_ResetAtomicCounter() imageStore(rw_spd_global_atomic, FfxInt32x2(0, 0), uvec4(0u, 0u, 0u, 0u))
// The pyramid keeps the shading change's level and level 5; the levels between them are not stored.
#define SPD_SetMipmap(iPxPos, slice, value)                                                                            \
    if ((slice) == FFXM_FSR2_SHADING_CHANGE_MIP_LEVEL)                                                                  \
        imageStore(rw_img_mip_shading_change, iPxPos, vec4(value, 0.0, 0.0, 0.0));                                     \
    else if ((slice) == 5u)                                                                                            \
        imageStore(rw_img_mip_5, iPxPos, vec4(value, 0.0, 0.0, 0.0))
#endif

#endif
