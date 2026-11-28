// An impostor's corner (render/instances.hpp, renderer_bgfx README "Instances"): the instance's quad faces the camera
// about the world's up and shows the atlas view nearest the camera's azimuth around the object. `footScale`
// (i_data0): foot xyz, height scale; `axes` (i_data1): the object's x and z axes in xz.
uniform vec4 u_fxImpostor[17]; // [k] view k's extent, [8 + k] its atlas coordinates, [16] x fade end, y 1 / fade length

void ffImpostor(vec2 corner, vec4 footScale, vec4 axes, out vec4 viewPos, out vec3 viewNormal, out vec4 uv, out float fade)
{
    vec3 foot = mul(u_model[0], vec4(footScale.xyz, 1.0)).xyz;
    vec3 up = normalize(mul(u_model[0], vec4(0.0, 1.0, 0.0, 0.0)).xyz);
    vec3 axisX = mul(u_model[0], vec4(axes.x, 0.0, axes.y, 0.0)).xyz;
    vec3 axisZ = mul(u_model[0], vec4(axes.z, 0.0, axes.w, 0.0)).xyz;
    vec3 toEye = -foot - up * dot(-foot, up);
    // Straight above the foot any side will do.
    vec3 d = dot(toEye, toEye) > 1e-8 ? normalize(toEye) : normalize(axisX);
    float azimuth = atan2(dot(d, axisZ), dot(d, axisX));
    int k = int(mod(floor(azimuth * (4.0 / 3.14159265) + 0.5), 8.0));
    vec4 extent = u_fxImpostor[k];
    vec4 rect = u_fxImpostor[8 + k];
    vec3 across = cross(up, d);
    vec3 P = foot + across * (mix(extent.x, extent.y, corner.x) * length(axes.xy)) +
             up * (mix(extent.z, extent.w, corner.y) * footScale.w);
    viewPos = vec4(P, 1.0);
    viewNormal = d;
    uv = vec4(mix(rect.x, rect.y, corner.x), mix(rect.z, rect.w, corner.y), 0.0, 1.0);
    fade = clamp((u_fxImpostor[16].x - length(foot)) * u_fxImpostor[16].y, 0.0, 1.0);
}
