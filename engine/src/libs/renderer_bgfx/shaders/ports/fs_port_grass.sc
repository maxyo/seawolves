$input v_color0, v_color1, v_texcoord0, v_texcoord1, v_texcoord2, v_texcoord3, v_texcoord4, v_fog, v_normal, v_position
// The grass of a game lit by its hours (src/shim/ports.cpp, the grass port's lit fragment; effects::Lighting::
// prepare_port): its blades lit as the ground they stand on, in linear light, as Caribbean Legend's grass is (its
// forward grass program): the albedo times the sun on the clump's normal with the sun's shadow plus the sky's
// ambient on it, times the exposure, written in the picture's encoding as the materials write it. The games lit by
// their scripts' weather keep the fixed-function stages of their grass technique.
// fs_port_grass_shadow (CMakeLists.txt) defines FX_LIGHT_SHADOW: the sun's maps on stage 15 (fx::kShadowMapStage; the
// port binds only stage 0), for the presets that make them; this one draws without the sun's shadow.
#define FX_LIGHT_PER_PIXEL 1
#define FX_LIGHT_HEMISPHERE 1
#define FF_SCENE_ENCODED 1 // its light is written in the picture's encoding below
#include "ff_finish.sh"
#include "fx_lighting.sh"
#include "fx_tonemap.sh"
#include "fx_common.sh"

SAMPLER2D(s_tex0, 0); // the grass atlas (stage 0)

void main()
{
    vec4 albedo = texture2D(s_tex0, v_texcoord0.xy);
    albedo.a *= v_color0.a; // the blade's level-of-detail fade (vs_port_grass oD0.w)
    // Their grass is cut at 180/255 and not blended; the technique's alpha test (ref 80) and blend then see 0 or 1.
    albedo.a = albedo.a >= 180.0 / 255.0 ? 1.0 : 0.0;
    vec3 P = v_position.xyz;
    vec3 N = normalize(v_normal.xyz);
    vec3 L = u_fxLight[0].xyz;
    float facing = max(dot(N, L), 0.0);
    float sun = facing > 0.0 ? facing * fxSunShadow(P, N) : 0.0;
    vec3 color = fxSrgbDecode(albedo.rgb) * (fxLightColor(u_fxLight[1].rgb) * sun + fxAmbient(N));
    color = fxSceneCompress(color * u_fxSceneOut.x);
    gl_FragColor = ffFinish(vec4(sqrt(clamp(color, 0.0, 1.0)), albedo.a));
}
