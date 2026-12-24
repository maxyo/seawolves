$input a_position, a_texcoord0
$output v_misc
// A lamp's corona (fx::Halos): a_position clip xyz, a_texcoord0 the offset from its centre in shares of its reach and
// the clip w.
#include "fx_common.sh"

void main()
{
    gl_Position = vec4(a_position, a_texcoord0.z);
    v_misc = vec4(a_texcoord0.xy, 0.0, 0.0);
}
