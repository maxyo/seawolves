/* Shader 33 source */
#version 310 es
precision highp float;
precision highp int;

uniform vec4 u_fxWobble[2];
uniform highp sampler2D s_fxScene;

in vec2 v_uv;
layout(location = 0) out vec4 bgfx_FragColor;

void main()
{
    vec2 _21 = v_uv;
    bool _36 = u_fxWobble[0].y > 0.5;
    vec2 _128;
    if (_36)
    {
        vec2 _124 = _21;
        _124.y = 1.0 - _21.y;
        _128 = _124;
    }
    else
    {
        _128 = _21;
    }
    vec2 _71 = (_128 * u_fxWobble[1].xy) + (u_fxWobble[1].zw * (vec2(1.0) + sin(vec2(u_fxWobble[0].x) + (_128 * 50.265483856201171875))));
    vec2 _129;
    if (_36)
    {
        vec2 _127 = _71;
        _127.y = 1.0 - _71.y;
        _129 = _127;
    }
    else
    {
        _129 = _71;
    }
    bgfx_FragColor = vec4(texture(s_fxScene, _129).xyz, 1.0);
}


/* Compile status: ok */
/* Log Info: */
