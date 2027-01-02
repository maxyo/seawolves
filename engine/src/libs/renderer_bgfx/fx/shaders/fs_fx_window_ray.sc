$input v_misc
// A beam of daylight before a window (fx::WindowRays): the light gathered on the way from the eye to what is seen,
// between the beam's sides. u_windowRay[0..2]: the rows from view space to the place in the beam (0..1 inside, z along
// it); [3] rgb the light; [4] from a depth texel to the distance.
#include "fx_common.sh"

SAMPLER2D(s_fxSceneDepth, 0);
uniform vec4 u_windowRay[5];

#define STEPS 6

void main()
{
    vec3 way = vec3(v_misc.xy, 1.0);
    vec3 from = vec3(u_windowRay[0].w, u_windowRay[1].w, u_windowRay[2].w);
    vec3 along = vec3(dot(u_windowRay[0].xyz, way), dot(u_windowRay[1].xyz, way), dot(u_windowRay[2].xyz, way));
    along += vec3(equal(along, vec3_splat(0.0))) * 1e-6;
    vec3 a = -from / along;
    vec3 b = (vec3_splat(1.0) - from) / along;
    vec3 near = min(a, b);
    vec3 far = max(a, b);
    // The glows' target is half the scene's size.
    float d = texelFetch(s_fxSceneDepth, ivec2(gl_FragCoord.xy * 2.0), 0).r;
    float seen = u_windowRay[4].y / (d * u_windowRay[4].z + u_windowRay[4].w - u_windowRay[4].x);
    float enter = max(max(near.x, near.y), max(near.z, 0.0));
    float leave = min(min(far.x, far.y), far.z);
    leave = min(leave, seen);
    if (leave <= enter)
        discard;
    float stride = (leave - enter) / float(STEPS);
    float at = enter + stride * fxNoise(gl_FragCoord.xy);
    float light = 0.0;
    for (int i = 0; i < STEPS; ++i)
    {
        vec3 q = from + along * at;
        vec2 side = smoothstep(vec2_splat(0.0), vec2_splat(0.25), min(q.xy, vec2_splat(1.0) - q.xy));
        float fade = clamp(1.0 - q.z, 0.0, 1.0);
        light += side.x * side.y * fade * fade;
        at += stride;
    }
    // Of a beam a metre thick.
    light *= stride * length(way);
    gl_FragColor = vec4(u_windowRay[3].rgb * (1.0 - exp(-light)), 0.0);
}
