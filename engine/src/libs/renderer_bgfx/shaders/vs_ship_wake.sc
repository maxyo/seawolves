$input a_position
$output v_texcoord0
// The passes of a game's FFT ship wake (src/effects/ship_wake.cpp): one triangle over the whole target; the pixel
// programs place each texel by gl_FragCoord.
#include "storm_common.sh"

void main()
{
    gl_Position = vec4(a_position.xy, 0.5, 1.0);
    v_texcoord0 = vec4(a_position.xy, 0.0, 1.0);
}
