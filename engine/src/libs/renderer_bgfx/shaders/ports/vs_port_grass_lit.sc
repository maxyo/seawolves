$input a_position
$output v_color0, v_color1, v_texcoord0, v_texcoord1, v_texcoord2, v_texcoord3, v_texcoord4, v_fog, v_normal, v_position
// The grass port (vs_port_grass.sc) for its lit fragment in a game lit by its hours (fs_port_grass.sc): also the
// blade's place and its clump's normal in view space (c83..c86 the view matrix).
#define PORT_GRASS_LIT 1
#include "port_grass.sh"
