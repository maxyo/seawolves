$input a_position, a_texcoord0
$output v_misc
// A rectangle of clip space for the glows of shining surfaces (fx::SurfaceHalos): v_misc.xy the place in their atlas.
#include "fx_common.sh"

void main()
{
    gl_Position = vec4(a_position, a_texcoord0.z);
    v_misc = vec4(a_texcoord0.xy, 0.0, 0.0);
}
