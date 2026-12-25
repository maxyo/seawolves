$input a_position, a_texcoord0
$output v_misc
// A lamp's surface into its tile of the glows' atlas (fx::SurfaceHalos): v_misc its texture coordinates and clip w.
#include "fx_common.sh"

uniform mat4 u_surfaceClip;

void main()
{
    gl_Position = mul(u_surfaceClip, vec4(a_position, 1.0));
    v_misc = vec4(a_texcoord0.xy, gl_Position.w, 0.0);
}
