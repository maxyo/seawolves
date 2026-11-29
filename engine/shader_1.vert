/* Shader 1 source */
#version 310 es

uniform mat4 u_modelViewProj;

layout(location = 2) in vec3 a_position;
out vec2 v_texcoord0;
layout(location = 3) in vec2 a_texcoord0;
out vec4 v_color0;
layout(location = 0) in vec4 a_color0;
out vec4 v_color1;
layout(location = 1) in vec4 a_color1;

void main()
{
    gl_Position = u_modelViewProj * vec4(a_position, 1.0);
    v_texcoord0 = a_texcoord0;
    v_color0 = a_color0;
    v_color1 = a_color1;
}


/* Compile status: ok */
/* Log Info: */
