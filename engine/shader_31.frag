/* Shader 31 source */
#version 310 es
precision highp float;
precision highp int;

uniform vec4 u_fxFsr[4];
uniform highp sampler2D s_fxScene;

in vec2 v_uv;
layout(location = 0) out vec4 bgfx_FragColor;

void main()
{
    ivec2 _894 = ivec2(uvec2(floor(v_uv * u_fxFsr[3].zw)));
    ivec2 _1271 = ivec2(u_fxFsr[3].zw) - ivec2(1);
    vec4 _1277 = texelFetch(s_fxScene, clamp(_894 + ivec2(0, -1), ivec2(0), _1271), 0);
    vec4 _1296 = texelFetch(s_fxScene, clamp(_894 + ivec2(-1, 0), ivec2(0), _1271), 0);
    vec4 _1315 = texelFetch(s_fxScene, clamp(_894, ivec2(0), _1271), 0);
    vec4 _1334 = texelFetch(s_fxScene, clamp(_894 + ivec2(1, 0), ivec2(0), _1271), 0);
    vec4 _1353 = texelFetch(s_fxScene, clamp(_894 + ivec2(0, 1), ivec2(0), _1271), 0);
    float _915 = _1277.x;
    float _917 = _1277.y;
    float _919 = _1277.z;
    float _921 = _1296.x;
    float _923 = _1296.y;
    float _925 = _1296.z;
    float _927 = _1315.x;
    float _929 = _1315.y;
    float _931 = _1315.z;
    float _933 = _1334.x;
    float _935 = _1334.y;
    float _937 = _1334.z;
    float _939 = _1353.x;
    float _941 = _1353.y;
    float _943 = _1353.z;
    float _987 = (_919 * 0.5) + ((_915 * 0.5) + _917);
    float _996 = (_925 * 0.5) + ((_921 * 0.5) + _923);
    float _1005 = (_931 * 0.5) + ((_927 * 0.5) + _929);
    float _1014 = (_937 * 0.5) + ((_933 * 0.5) + _935);
    float _1023 = (_943 * 0.5) + ((_939 * 0.5) + _941);
    float _1057 = max(max(_987, max(_996, _1005)), max(_1014, _1023)) - min(min(_987, min(_996, _1005)), min(_1014, _1023));
    float _1438 = uintBitsToFloat(2129764351u - floatBitsToUint(_1057));
    float _1071 = min(min(_915, min(_921, _933)), _939);
    float _1077 = min(min(_917, min(_923, _935)), _941);
    float _1083 = min(min(_919, min(_925, _937)), _943);
    float _1089 = max(max(_915, max(_921, _933)), _939);
    float _1095 = max(max(_917, max(_923, _935)), _941);
    float _1101 = max(max(_919, max(_925, _937)), _943);
    float _1194 = (max(-0.1875, min(max(max(-(min(_1071, _927) * (0.25 / _1089)), (1.0 - max(_1089, _927)) * (1.0 / ((4.0 * _1071) + (-4.0)))), max(max(-(min(_1077, _929) * (0.25 / _1095)), (1.0 - max(_1095, _929)) * (1.0 / ((4.0 * _1077) + (-4.0)))), max(-(min(_1083, _931) * (0.25 / _1101)), (1.0 - max(_1101, _931)) * (1.0 / ((4.0 * _1083) + (-4.0)))))), 0.0)) * uintBitsToFloat(floatBitsToUint(u_fxFsr[0]).x)) * (((-0.5) * clamp(abs((0.25 * (((_987 + _996) + _1014) + _1023)) - _1005) * (_1438 * (((-_1438) * _1057) + 2.0)), 0.0, 1.0)) + 1.0);
    float _1199 = (4.0 * _1194) + 1.0;
    float _1615 = uintBitsToFloat(2129764351u - floatBitsToUint(_1199));
    float _1623 = _1615 * (((-_1615) * _1199) + 2.0);
    bgfx_FragColor = vec4(((_1194 * (((_915 + _921) + _939) + _933)) + _927) * _1623, ((_1194 * (((_917 + _923) + _941) + _935)) + _929) * _1623, ((_1194 * (((_919 + _925) + _943) + _937)) + _931) * _1623, 1.0);
}


/* Compile status: ok */
/* Log Info: */
