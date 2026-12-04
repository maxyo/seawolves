$input v_uv
// Arm ASR, its first pass (fx_asr.sh): the motion vectors and depth dilated to the nearest surface around each pixel,
// the input's luma for the locks, and the previous frame's depth reconstructed by moving each pixel back
// (render size).
#define FSR2_BIND_SRV_INPUT_MOTION_VECTORS 0
#define FSR2_BIND_SRV_INPUT_DEPTH 1
#define FSR2_BIND_SRV_INPUT_COLOR 2
#define FSR2_BIND_UAV_RECONSTRUCTED_PREV_NEAREST_DEPTH 3
#include "fx_common.sh"
#include <bgfx_compute.sh>
#include "fx_asr.sh"
#include "fsr2/ffxm_fsr2_common.h"
#include "fsr2/ffxm_fsr2_sample.h"
#include "fsr2/ffxm_fsr2_reconstruct_dilated_velocity_and_previous_depth.h"

void main()
{
    ReconstructPrevDepthOutputs result = ReconstructAndDilate(FfxInt32x2(gl_FragCoord.xy));
    gl_FragData[0] = vec4(result.fDepth, 0.0, 0.0, 0.0);
    gl_FragData[1] = vec4(result.fMotionVector, 0.0, 0.0);
    gl_FragData[2] = vec4(result.fLuma, 0.0, 0.0, 0.0);
}
