/* Shader 35 source */
#version 310 es
precision highp float;
precision highp int;

uniform vec4 u_fxFsr[4];
uniform highp sampler2D s_fxScene;
uniform highp sampler2D s_fxSceneDepth;

in vec2 v_uv;
layout(location = 0) out vec4 bgfx_FragColor;

void main()
{
    ivec2 _901 = ivec2(uvec2(floor(v_uv * u_fxFsr[3].zw)));
    ivec2 _1278 = ivec2(u_fxFsr[3].zw) - ivec2(1);
    vec4 _1284 = texelFetch(s_fxScene, clamp(_901 + ivec2(0, -1), ivec2(0), _1278), 0);
    vec4 _1303 = texelFetch(s_fxScene, clamp(_901 + ivec2(-1, 0), ivec2(0), _1278), 0);
    vec4 _1322 = texelFetch(s_fxScene, clamp(_901, ivec2(0), _1278), 0);
    vec4 _1341 = texelFetch(s_fxScene, clamp(_901 + ivec2(1, 0), ivec2(0), _1278), 0);
    vec4 _1360 = texelFetch(s_fxScene, clamp(_901 + ivec2(0, 1), ivec2(0), _1278), 0);
    float _922 = _1284.x;
    float _924 = _1284.y;
    float _926 = _1284.z;
    float _928 = _1303.x;
    float _930 = _1303.y;
    float _932 = _1303.z;
    float _934 = _1322.x;
    float _936 = _1322.y;
    float _938 = _1322.z;
    float _940 = _1341.x;
    float _942 = _1341.y;
    float _944 = _1341.z;
    float _946 = _1360.x;
    float _948 = _1360.y;
    float _950 = _1360.z;
    float _994 = (_926 * 0.5) + ((_922 * 0.5) + _924);
    float _1003 = (_932 * 0.5) + ((_928 * 0.5) + _930);
    float _1012 = (_938 * 0.5) + ((_934 * 0.5) + _936);
    float _1021 = (_944 * 0.5) + ((_940 * 0.5) + _942);
    float _1030 = (_950 * 0.5) + ((_946 * 0.5) + _948);
    float _1064 = max(max(_994, max(_1003, _1012)), max(_1021, _1030)) - min(min(_994, min(_1003, _1012)), min(_1021, _1030));
    float _1445 = uintBitsToFloat(2129764351u - floatBitsToUint(_1064));
    float _1078 = min(min(_922, min(_928, _940)), _946);
    float _1084 = min(min(_924, min(_930, _942)), _948);
    float _1090 = min(min(_926, min(_932, _944)), _950);
    float _1096 = max(max(_922, max(_928, _940)), _946);
    float _1102 = max(max(_924, max(_930, _942)), _948);
    float _1108 = max(max(_926, max(_932, _944)), _950);
    float _1201 = (max(-0.1875, min(max(max(-(min(_1078, _934) * (0.25 / _1096)), (1.0 - max(_1096, _934)) * (1.0 / ((4.0 * _1078) + (-4.0)))), max(max(-(min(_1084, _936) * (0.25 / _1102)), (1.0 - max(_1102, _936)) * (1.0 / ((4.0 * _1084) + (-4.0)))), max(-(min(_1090, _938) * (0.25 / _1108)), (1.0 - max(_1108, _938)) * (1.0 / ((4.0 * _1090) + (-4.0)))))), 0.0)) * uintBitsToFloat(floatBitsToUint(u_fxFsr[0]).x)) * (((-0.5) * clamp(abs((0.25 * (((_994 + _1003) + _1021) + _1030)) - _1012) * (_1445 * (((-_1445) * _1064) + 2.0)), 0.0, 1.0)) + 1.0);
    float _1206 = (4.0 * _1201) + 1.0;
    float _1622 = uintBitsToFloat(2129764351u - floatBitsToUint(_1206));
    float _1630 = _1622 * (((-_1622) * _1206) + 2.0);
    bgfx_FragColor = vec4(((_1201 * (((_922 + _928) + _946) + _940)) + _934) * _1630, ((_1201 * (((_924 + _930) + _948) + _942)) + _936) * _1630, ((_1201 * (((_926 + _932) + _950) + _944)) + _938) * _1630, 1.0);
    gl_FragDepth = texture(s_fxSceneDepth, v_uv).x;
}


/* Compile status: ok */
/* Log Info: */
