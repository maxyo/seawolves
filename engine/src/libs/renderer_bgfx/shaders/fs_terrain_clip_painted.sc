$input v_texcoord0, v_texcoord2, v_texcoord3, v_texcoord4, v_normal, v_position, v_matDiffuse
// The ground's clip of a painted ground: its slots and roads as the material programs blend them, times its stage 1.
#include "storm_common.sh"
#include "ff_painted.sh"
#include "ff_stage1.sh"
#include "ff_clip_write.sh"

SAMPLER2D(s_clipStage1, 5); // its stage 1 (second texture coordinates), with u_fxClipPainted.w > 0
// xyz the clip's centre and base in the world; w 1 / the clip's height range, negative without a stage 1
uniform vec4 u_fxClipPainted;

void main()
{
    vec3 up = dot(v_normal.xyz, v_normal.xyz) > 1e-8 ? normalize(v_normal.xyz) : vec3(0.0, 1.0, 0.0);
    FfPaintedPoint at = ffPaintedPoint(v_texcoord0.xy, v_position.xyz + u_fxClipPainted.xyz, up);
    FfPainted ground = ffPainted(at, v_texcoord2.xyz, v_texcoord3, v_texcoord4, dFdx(v_texcoord4), dFdy(v_texcoord4),
                                 vec2(v_texcoord2.w * 0.5, v_matDiffuse.x), v_matDiffuse.yz);
    vec3 colour = ground.colour;
    if (u_fxClipPainted.w > 0.0)
        colour *= fxSrgbDecode(texture2D(s_clipStage1, v_texcoord0.zw).rgb) * FF_STAGE1_FACTOR;
    ffClipWrite(colour, ground.roughness, ground.occlusion, up, v_position.y * abs(u_fxClipPainted.w));
}
