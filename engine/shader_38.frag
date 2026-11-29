/* Shader 38 source */
#version 310 es
precision highp float;
precision highp int;

layout(location = 0) out vec4 bgfx_FragColor;
in vec4 v_texcoord0;

void main()
{
    bgfx_FragColor = v_texcoord0;
}


/* Compile status: ok */
/* Log Info: */
