/* Shader 4 source */
#version 310 es

uniform vec4 bgfx_clear_depth;

layout(location = 0) in vec3 a_position;

void main()
{
    gl_Position = vec4(a_position.xy, bgfx_clear_depth.x, 1.0);
}


/* Compile status: ok */
/* Log Info: */
