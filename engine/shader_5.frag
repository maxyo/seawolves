/* Shader 5 source */
#version 310 es
precision mediump float;
precision highp int;

uniform highp vec4 bgfx_clear_color[8];

layout(location = 0) out highp vec4 bgfx_FragColor;

void main()
{
    bgfx_FragColor = bgfx_clear_color[0];
}


/* Compile status: ok */
/* Log Info: */
