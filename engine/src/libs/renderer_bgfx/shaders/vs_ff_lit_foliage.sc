$input a_position, a_normal, a_color0, a_color1, a_texcoord0, a_texcoord1, a_texcoord2, a_texcoord3, i_data0, i_data1, i_data2
$output v_color0, v_color1, v_texcoord0, v_texcoord1, v_texcoord2, v_texcoord3, v_texcoord4, v_fog, v_normal, v_position, v_matDiffuse, v_matAmbient
#define FX_FF_LIT 1
#define FF_FOLIAGE_MESH 1
#include "ff_vertex.sh"
