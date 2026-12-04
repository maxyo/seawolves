$input v_uv
#include "fx_common.sh"

SAMPLER2D(s_fxScene, 0);
#if FX_DEPTH
// The scene's depth into the target's (nearest), when this copy writes the display-size picture last (fs_fx_easu.sc).
SAMPLER2D(s_fxSceneDepth, 1);
#endif

void main()
{
    gl_FragColor = vec4(texture2D(s_fxScene, v_uv).rgb, 1.0);
#if FX_DEPTH
    gl_FragDepth = texture2D(s_fxSceneDepth, v_uv).r;
#endif
}
