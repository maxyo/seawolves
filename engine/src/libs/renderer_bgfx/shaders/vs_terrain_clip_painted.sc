$input a_position, a_normal, a_color0, a_color1, a_texcoord0, a_texcoord1, a_texcoord2, a_texcoord3
$output v_texcoord0, v_texcoord2, v_texcoord3, v_texcoord4, v_normal, v_position, v_matDiffuse
// The ground's clip of a painted ground: vs_terrain_clip.sc with the painting's numbers.
#include "storm_common.sh"
#include "ff_painted_vertex.sh"

uniform mat4 u_fxClipToVolume;

void main()
{
    gl_Position = mul(u_modelViewProj, vec4(a_position.xyz, 1.0));
    v_texcoord0 = vec4(a_texcoord0.xy, a_texcoord1.xy);
    v_texcoord2 = a_color0;
    v_texcoord3 = ffPaintedLayers(a_color1.xy);
    v_texcoord4 = vec4(a_texcoord2.xy, a_texcoord3.xy);
    v_matDiffuse = ffPaintedRoads(a_color1.zw);
    v_normal = vec4(mul(u_fxClipToVolume, vec4(mul(u_model[0], vec4(a_normal, 0.0)).xyz, 0.0)).xyz, 0.0);
    v_position = vec4(mul(u_fxClipToVolume, mul(u_model[0], vec4(a_position.xyz, 1.0))).xyz, 1.0);
}
