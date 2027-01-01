$input a_position, a_texcoord0
$output v_uv
// Full-screen triangle at the near plane.
#include "fx_common.sh"

void main()
{
#if BGFX_SHADER_LANGUAGE_GLSL
    gl_Position = vec4(a_position.xy, -1.0, 1.0); // its clip space starts at -1
#else
    gl_Position = vec4(a_position.xy, 0.0, 1.0);
#endif
    v_uv = a_texcoord0.xy;
}
