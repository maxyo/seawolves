/* Shader 26 source */
#version 310 es

invariant gl_Position;

layout(location = 0) in vec3 a_position;
out vec2 v_uv;
layout(location = 1) in vec3 a_texcoord0;

void main()
{
    vec4 _26 = vec4(a_position.xy, 0.0, 1.0);
    gl_Position = _26;
    v_uv = a_texcoord0.xy;
}


/* Compile status: ok */
/* Log Info: */
