/* Shader 19 source */
#version 310 es
precision mediump float;
precision highp int;

uniform highp vec4 bgfx_clear_color[8];

layout(location = 0) out highp vec4 bgfx_FragData[8];

void main()
{
    bgfx_FragData[0] = bgfx_clear_color[0];
    bgfx_FragData[1] = bgfx_clear_color[1];
    bgfx_FragData[2] = bgfx_clear_color[2];
    bgfx_FragData[3] = bgfx_clear_color[3];
    bgfx_FragData[4] = bgfx_clear_color[4];
    bgfx_FragData[5] = bgfx_clear_color[5];
    bgfx_FragData[6] = bgfx_clear_color[6];
    bgfx_FragData[7] = bgfx_clear_color[7];
}


/* Compile status: ok */
/* Log Info: */
