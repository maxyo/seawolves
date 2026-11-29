/* Shader 22 source */
#version 310 es

invariant gl_Position;

uniform vec4 u_blitUv;

layout(location = 0) in vec4 a_position;
out vec4 v_texcoord0;
layout(location = 1) in vec4 a_texcoord0;

void main()
{
    vec4 _25 = vec4(a_position.xy, 0.0, 1.0);
    gl_Position = _25;
    v_texcoord0 = vec4(u_blitUv.xy + (a_texcoord0.xy * u_blitUv.zw), 0.0, 1.0);
}


/* Compile status: ok */
/* Log Info: */
