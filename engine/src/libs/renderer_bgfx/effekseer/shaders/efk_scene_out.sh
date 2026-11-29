// The colour an Effekseer draw writes into the scene picture: every Effekseer fragment shader ends here, efkbgfx's
// (patches/efkbgfx-storm.patch) and the materials' (src/effekseer/material_compiler.cpp), so the encoding of these
// draws into the scene target changes in this one place. Plain GLSL: bgfx's shaderc and glslang both read it.
vec4 efkSceneOut(vec4 color)
{
    return color;
}
