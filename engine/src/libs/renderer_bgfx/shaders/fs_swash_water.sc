$input v_texcoord0, v_texcoord1
// The swash's water and surf (vs_swash_water.sc): [0] the surface's height above the still level, or far below where
// the place's shore field does not cover the texel, the coverage, the shoreward direction; [1] the breakers' phase
// without the clock's whole turns, their lull.
#include "storm_common.sh"

#define SWASH_NO_WATER -64.0

void main()
{
    bool covered = v_texcoord0.y > 0.0001;
    gl_FragData[0] = vec4(covered ? v_texcoord0.x : SWASH_NO_WATER, v_texcoord0.y, v_texcoord0.zw);
    gl_FragData[1] = vec4(v_texcoord1.xy, 0.0, 1.0);
}
