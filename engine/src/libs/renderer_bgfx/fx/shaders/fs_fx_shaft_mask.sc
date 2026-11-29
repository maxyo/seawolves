$input v_uv
// The source of the sun's or moon's shafts as Caribbean Legend's engine finds it (its light_shaft_mask.frag): the sky
// (the cleared depth) above the horizon within a few source radii of the light, e^(-2 r^2) fading out by r^2 = 4, r the
// angle to the light over the radius (r^2 = 2 (1 - cos) / radius^2). Drawn at half the scene's size.
#include "fx_common.sh"

SAMPLER2D(s_fxSceneDepth, 1);
uniform vec4 u_fxShaftLight; // xyz: towards the light, view space; w: the source radius (radians)
uniform vec4 u_fxShaftUp;    // xyz: up, view space; w: 1 when the scene's rows run bottom-up (GL)
uniform vec4 u_fxShaftView;  // x: 1 / projection[0][0], y: 1 / projection[1][1]

void main()
{
    if (texture2D(s_fxSceneDepth, v_uv).r < 1.0)
    {
        gl_FragColor = vec4_splat(0.0);
        return;
    }
    float row = u_fxShaftUp.w > 0.5 ? 1.0 - v_uv.y : v_uv.y;
    vec3 direction = normalize(vec3((v_uv.x * 2.0 - 1.0) * u_fxShaftView.x, (1.0 - row * 2.0) * u_fxShaftView.y, 1.0));
    float r2 = max(2.0 * (1.0 - dot(direction, u_fxShaftLight.xyz)), 0.0) / max(u_fxShaftLight.w * u_fxShaftLight.w, 1e-6);
    float source = dot(direction, u_fxShaftUp.xyz) > 0.0 && r2 < 4.0 ? exp(-2.0 * r2) * (1.0 - smoothstep(1.0, 4.0, r2))
                                                                       : 0.0;
    gl_FragColor = vec4(source, 0.0, 0.0, 1.0);
}
