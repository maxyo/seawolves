$input a_position, a_texcoord0
$output v_misc
// A beam of daylight before a window (fx::WindowRays): the part of the picture it takes up, v_misc.xy the way from the
// eye in view space at z 1.
#include "fx_common.sh"

void main()
{
    gl_Position = vec4(a_position.xy, 0.0, 1.0);
    v_misc = vec4(a_texcoord0.xy, 0.0, 0.0);
}
