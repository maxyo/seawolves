$input v_uv
// Arm ASR, its second pass (fx_asr.sh): where the reconstructed previous depth says the surface was not seen, the
// history is not trusted; the input colour prepared for the accumulation (render size).
#define FSR2_BIND_SRV_RECONSTRUCTED_PREV_NEAREST_DEPTH 0
#define FSR2_BIND_SRV_DILATED_MOTION_VECTORS 1
#define FSR2_BIND_SRV_DILATED_DEPTH 2
#define FSR2_BIND_SRV_REACTIVE_MASK 3
#define FSR2_BIND_SRV_TRANSPARENCY_AND_COMPOSITION_MASK 4
#define FSR2_BIND_SRV_PREVIOUS_DILATED_MOTION_VECTORS 5
#define FSR2_BIND_SRV_INPUT_MOTION_VECTORS 6
#define FSR2_BIND_SRV_INPUT_COLOR 7
#define FSR2_BIND_SRV_INPUT_DEPTH 8
#include "fx_common.sh"
#include <bgfx_compute.sh>
#include "fx_asr.sh"
#include "fsr2/ffxm_fsr2_common.h"
#include "fsr2/ffxm_fsr2_sample.h"
#include "fsr2/ffxm_fsr2_depth_clip.h"

void main()
{
    DepthClipOutputs result = DepthClip(FfxInt32x2(gl_FragCoord.xy));
    gl_FragData[0] = vec4(result.fDilatedReactiveMasks, 0.0, 0.0);
    gl_FragData[1] = result.fTonemapped;
}
