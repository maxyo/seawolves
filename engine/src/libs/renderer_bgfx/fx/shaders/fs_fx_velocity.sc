$input v_uv
// The scene's motion vectors as the camera moved (fx/velocity.hpp): every pixel, reprojected through its depth.
#include "fx_common.sh"
#include "fx_velocity.sh"

SAMPLER2D(s_fxSceneDepth, 0);

void main()
{
    float depth = texelFetch(s_fxSceneDepth, ivec2(gl_FragCoord.xy), 0).r;
    gl_FragColor = fxVelocity(gl_FragCoord.xy, depth);
}
