$input a_position, a_texcoord0, a_texcoord1, a_texcoord2
$output v_texcoord0, v_texcoord1, v_texcoord2
// The ships' foam patches into the ship wake's foam (src/effects/ship_wake.cpp): one rectangle per patch, its corner
// given in clip space; the patch's centre, axis, shape and state passed on unchanged (the pixel program places each texel by
// gl_FragCoord, as the wake's pass does).
#include "storm_common.sh"

void main()
{
    gl_Position = vec4(a_position.xy, 0.5, 1.0);
    v_texcoord0 = a_texcoord0;
    v_texcoord1 = a_texcoord1;
    v_texcoord2 = a_texcoord2;
}
