// Caribbean Legend multiplies a model's stage 1 (a baked light map made for the old engine's modulate-2x, loaded in
// an sRGB format) into the colour as light, times its camera's ao_factor: the engine's default ao_texture_factor 5.
// Read by the material programs (fs_ff_pbr.sc) and the ground's clip (fs_terrain_clip.sc).
#ifndef FF_STAGE1_SH
#define FF_STAGE1_SH
#define FF_STAGE1_FACTOR 5.0
#endif
