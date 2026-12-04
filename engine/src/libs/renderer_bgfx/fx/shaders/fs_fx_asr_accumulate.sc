$input v_uv
// Arm ASR, its accumulation (fx_asr.sh): the jittered input reprojected into the history at the display size, locked
// where thin features were found; the upscaled picture (display size).
#define FSR2_BIND_SRV_DILATED_REACTIVE_MASKS 1
#define FSR2_BIND_SRV_DILATED_MOTION_VECTORS 2
#define FSR2_BIND_SRV_INTERNAL_UPSCALED 3
#define FSR2_BIND_SRV_LOCK_STATUS 4
#define FSR2_BIND_SRV_PREPARED_INPUT_COLOR 5
#define FSR2_BIND_SRV_LANCZOS_LUT 6
#define FSR2_BIND_SRV_UPSCALE_MAXIMUM_BIAS_LUT 7
#define FSR2_BIND_SRV_SCENE_LUMINANCE_MIPS 8
#define FSR2_BIND_SRV_AUTO_EXPOSURE 9
#define FSR2_BIND_SRV_LUMA_HISTORY 10
#define FSR2_BIND_SRV_TEMPORAL_REACTIVE 11
#define FSR2_BIND_UAV_NEW_LOCKS 12
#include "fx_common.sh"
#include <bgfx_compute.sh>
#include "fx_asr.sh"
#include "fsr2/ffxm_fsr2_common.h"
#include "fsr2/ffxm_fsr2_sample.h"
#include "fsr2/ffxm_fsr2_upsample.h"
#include "fsr2/ffxm_fsr2_postprocess_lock_status.h"
#include "fsr2/ffxm_fsr2_reproject.h"
#include "fsr2/ffxm_fsr2_accumulate.h"

void main()
{
    AccumulateOutputs result = Accumulate(FfxInt32x2(gl_FragCoord.xy));
    gl_FragData[0] = result.fColorAndWeight;
    gl_FragData[1] = vec4(result.fLockStatus, 0.0, 0.0);
    gl_FragData[2] = result.fLumaHistory;
    gl_FragData[3] = vec4(result.fColor, 1.0);
}
