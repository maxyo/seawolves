/* Shader 21 source */
#version 310 es
precision highp float;
precision highp int;

uniform highp sampler2D s_tex0;

layout(location = 0) out vec4 bgfx_FragColor;
in vec4 v_texcoord0;

void main()
{
    bgfx_FragColor = texture(s_tex0, v_texcoord0.xy);
}


/* Compile status: ok */
/* Log Info: */
