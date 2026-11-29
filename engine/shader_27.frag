/* Shader 27 source */
#version 310 es
precision highp float;
precision highp int;

uniform highp sampler2D s_fxScene;

layout(location = 0) out vec4 bgfx_FragColor;
in vec2 v_uv;

void main()
{
    bgfx_FragColor = vec4(texture(s_fxScene, v_uv).xyz, 1.0);
}


/* Compile status: ok */
/* Log Info: */
