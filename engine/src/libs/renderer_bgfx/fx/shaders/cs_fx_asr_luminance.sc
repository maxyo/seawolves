// Arm ASR, its luminance pyramid (fx_asr.sh, FidelityFX's single-pass downsampler): the input's log luminance at the
// level the shading change is told by and at level 5, and the exposure from its mean.
#define FSR2_BIND_SRV_INPUT_COLOR 0
#define FSR2_BIND_UAV_SPD_GLOBAL_ATOMIC 1
#define FSR2_BIND_UAV_EXPOSURE_MIP_LUMA_CHANGE 2
#define FSR2_BIND_UAV_EXPOSURE_MIP_5 3
#define FSR2_BIND_UAV_AUTO_EXPOSURE 4
#define FSR2_BIND_CB_SPD 1
// Shared memory instead of subgroup operations: GLES 3.2 has none.
#define FFXM_SPD_NO_WAVE_OPERATIONS 1
#include "fx_common.sh"
#include <bgfx_compute.sh>
#include "fx_asr.sh"
#include "fsr2/ffxm_fsr2_common.h"
#include "fsr2/ffxm_fsr2_compute_luminance_pyramid.h"

NUM_THREADS(256, 1, 1)
void main()
{
    ComputeAutoExposure(gl_WorkGroupID.xyz, gl_LocalInvocationIndex);
}
