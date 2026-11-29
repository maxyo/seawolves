/* Shader 2 source */
#version 310 es
precision mediump float;
precision highp int;

uniform highp sampler2D s_texColor;

in highp vec4 v_color1;
in highp vec4 v_color0;
in highp vec2 v_texcoord0;
layout(location = 0) out highp vec4 bgfx_FragColor;

void main()
{
    highp vec4 _24 = texture(s_texColor, v_texcoord0);
    highp vec4 _26 = mix(v_color1, v_color0, _24.xxxx);
    if (_26.w < 0.0039215688593685626983642578125)
    {
        discard;
    }
    bgfx_FragColor = _26;
}


/* Compile status: ok */
/* Log Info: */
