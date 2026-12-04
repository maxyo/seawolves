// Arm ASR, its lock pass (fx_asr.sh): thin features found in the input's luma lock the history at their display
// pixels; the reconstructed depth is cleared for the next frame.
#define FSR2_BIND_SRV_LOCK_INPUT_LUMA 0
#define FSR2_BIND_UAV_NEW_LOCKS 1
#define FSR2_BIND_UAV_RECONSTRUCTED_PREV_NEAREST_DEPTH 2
#include "fx_common.sh"
#include <bgfx_compute.sh>
#include "fx_asr.sh"
#include "fsr2/ffxm_fsr2_common.h"
#include "fsr2/ffxm_fsr2_sample.h"
#include "fsr2/ffxm_fsr2_lock.h"

NUM_THREADS(8, 8, 1)
void main()
{
    ComputeLock(FfxInt32x2(gl_GlobalInvocationID.xy));
}
