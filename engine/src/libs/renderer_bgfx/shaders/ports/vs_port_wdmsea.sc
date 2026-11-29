$input a_position, a_texcoord0, a_texcoord1
$output v_color0, v_color1, v_texcoord0, v_texcoord1, v_texcoord2, v_texcoord3, v_texcoord4, v_fog
// The world map's own sea model (technique WdmMapSea of src/techniques/worldmap/worldmap.fx, drawn by
// src/libs/worldmap/src/wdm_map_sea.cpp): passes both texture coordinates and the world position on to fs_port_wdmsea.
//
// Registers (WdmMapSea::LRender):
//   c0..c3   world * view * projection, as rows (vector * matrix)
//   c4..c7   world, as rows
#include "port_registers.sh"
#define PORT_VSC_COUNT PORT_VSC_WDMSEA
#include "port_vs.sh"

void main()
{
    vec4 p = vec4(a_position.xyz, 1.0);
    vec4 oPos = u_vsc[0] * p.x + u_vsc[1] * p.y + u_vsc[2] * p.z + u_vsc[3];
    vec4 world = u_vsc[4] * p.x + u_vsc[5] * p.y + u_vsc[6] * p.z + u_vsc[7];
    vec4 oT0 = vec4(a_texcoord0.xy, a_texcoord1.xy); // the normal maps' coordinates, the mask's
    vec4 oT1 = vec4(world.xyz, 1.0);
    vec4 none = vec4(0.0, 0.0, 0.0, 1.0);
    PORT_VS_OUTPUT(oPos, vec4_splat(1.0), vec4_splat(0.0), oT0, oT1, none, none, none, 1.0);
}
