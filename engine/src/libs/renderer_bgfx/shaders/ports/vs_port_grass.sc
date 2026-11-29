$input a_position
$output v_color0, v_color1, v_texcoord0, v_texcoord1, v_texcoord2, v_texcoord3, v_texcoord4, v_fog
// Port of the technique shader grass_main (vs_1_1) of src/techniques/effects/grass.fx, drawing from the static vertex
// buffer of src/libs/location/src/grass.cpp: first the per-blade wind, the bending around characters and the LOD blend
// the game once computed on the CPU for every vertex of every frame (Grass::RenderBlock, as it was until the grass
// moved to the GPU), then grass_main's instructions, one D3D9 instruction per line. For which blades are drawn the CPU
// keeps a set of blocks for the camera's cell and direction (Grass::UpdateVisible); this shader drops the blades of
// it the block's distance and LOD do not draw.
//
// Vertex: four 16-bit integers (Grass::GpuVertex, 8 bytes):
//   x, z: the blade's place in the buffer's window of blocks (Grass::UpdateWindow) in 1/32 of a block (block * 32 +
//         the step in the block, as the .grs file keeps it), the corner's x / z offset in the sign bit;
//   y: the blade's base height in 16383 steps between the lowest and the highest blade of the map, times 4, plus the
//      highest LOD that still draws the blade;
//   w: the blade's frame, height, width and angle, 4 bits each (the 0..15 of the .grs file).
// The position comes out as Grass::LoadData computes it (the step times GRASS_STEP plus the block's corner), the
// height within half a step.
//
// c0..c41 as for grass_main, set by Grass::Realize. Per frame (Grass::Realize):
//   c42 wind addition x, z, wind direction x, z times the direction factor
//   c43 wind direction x, z, wind force, the wind factor of the low quality
//   c44 phase 0, 3, 4, cos-phase 1     c45 sin-phase 2, 5, 6, wind power
//   c46 force^10 term, amplitude factor, quality (0..2), number of characters
//   c47 map start x, z, camera x, z    c48 min / max visible distance, min LOD, the lowest blade height
//   c49 the height step, the window's first block x, z on the minimap, the metres of the fade before the distance
//   c50 + 2i, c51 + 2i: character i position, its inertial position (GRASS_CHARACTERS, as in grass.cpp): the
//   characters touching a drawn blade (Grass::CharacterContacts)
//   c82 the grass cover (scene_data::GrassCover, a game's grass.json): x the metres it starts at, y 1 / its
//   transition's metres, z the share of the blades left beyond it, w 1 = on
//   c83..c86 the view matrix (world -> view, as c32..c35): the lit twin's view-space place and normal (vs_port_grass_lit.sc)
#include "port_grass.sh"
