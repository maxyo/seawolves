// Instanced draws (render/instances.hpp, renderer_bgfx README "Instances"). `footScale` (i_data0): foot xyz, height
// scale; `axes` (i_data1): the object's x and z axes in xz.
#ifdef FF_IMPOSTOR
uniform vec4 u_fxImpostor[16]; // [k] view k's extent, [8 + k] its atlas coordinates
#endif
// [0] x, y: the band's near and far edges in the instance's heights, z, w: their caps in metres; [1] x: the object's
// height at scale 1, y: the cross-fades' length, a share of their edge's distance (render::InstanceBand).
uniform vec4 u_fxInstanceBand[2];

// The instance's dither code at `distance` (src/libs/foliage lods.hpp FadeCode): 0..1 fading in, 1 drawn, 2..3 fading
// out; 0 and 3 draw nothing.
float ffInstanceFade(float distance, float heightScale)
{
    float h = u_fxInstanceBand[1].x * heightScale;
    float nearEdge = min(u_fxInstanceBand[0].x * h, u_fxInstanceBand[0].z);
    float farEdge = min(u_fxInstanceBand[0].y * h, u_fxInstanceBand[0].w);
    float share = u_fxInstanceBand[1].y;
    float fadeIn = nearEdge > 0.0 ? clamp((distance - nearEdge) / (share * nearEdge), 0.0, 1.0) : 1.0;
    float fadeOut = clamp((distance - farEdge) / (share * farEdge), 0.0, 1.0);
    return fadeIn < 1.0 ? fadeIn : (fadeOut > 0.0 ? 2.0 + fadeOut : 1.0);
}

#ifdef FF_IMPOSTOR
// The instance's quad faces the camera about the world's up and shows the atlas view nearest the camera's azimuth
// around the object.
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
    fade = ffInstanceFade(length(foot), footScale.w);
}
#endif

#ifdef FF_FOLIAGE_MESH
// The draw's vertex placed by the instance; its normal by the inverse transpose of the instance's scale.
void ffFoliageMesh(vec3 p, vec3 n, vec4 footScale, vec4 axes, out vec4 viewPos, out vec3 viewNormal, out float fade)
{
    vec3 axisX = vec3(axes.x, 0.0, axes.y);
    vec3 axisZ = vec3(axes.z, 0.0, axes.w);
    vec3 world = footScale.xyz + axisX * p.x + vec3(0.0, footScale.w * p.y, 0.0) + axisZ * p.z;
    vec3 normal = axisX * (n.x / dot(axisX, axisX)) + vec3(0.0, n.y / footScale.w, 0.0) + axisZ * (n.z / dot(axisZ, axisZ));
    viewPos = mul(u_model[0], vec4(world, 1.0));
    viewNormal = normalize(mul(u_model[0], vec4(normal, 0.0)).xyz);
    fade = ffInstanceFade(length(mul(u_model[0], vec4(footScale.xyz, 1.0)).xyz), footScale.w);
}
#endif
