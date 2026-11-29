# Effekseer on bgfx

Effects in the Effekseer format (`.efkefc` with its `.efkmodel` models, `.efkmat` materials, PNG, TGA and BC7 DDS
textures and curves), played and
drawn by the renderer; the engine's side is `include/storm/render/effekseer.hpp` and `src/effekseer/`, the game's side
the `Effects` entity (`libs/effects`).

## Parts

| Target | What |
| --- | --- |
| `storm_effekseer_runtime` | Effekseer's core and `EffekseerRendererCommon` at pin `effekseer` (1.80h), without the editor's network server and the default texture loader; its PNG (stb_image) and TGA decoders are used |
| `storm_efkbgfx` | efkbgfx's renderer at pin `efkbgfx` with `patches/efkbgfx-*.patch` (the reasons head the patch), its shaders embedded for OpenGL ES and Vulkan by `storm_bgfx_embed_shaders`; `src/shaders.cpp` creates them |
| `storm_effekseer_material_compiler` | Effekseer's GLSL generator of materials (`EffekseerMaterialCompiler/GLSLGenerator`, `Common`) at the same pin |
| `src/effekseer/` in `storm_bgfx` | the manager, the loaders, the textures, the materials and the draw |

Only the runtime and the generator are built from the pinned trees; nothing is vendored. glslang is ncnn's
(`cmake/ncnn.cmake`), the copy the relief networks already link. Licences: `third_party/licenses/Effekseer-MIT.txt`,
`efkbgfx-MIT.txt` (stb_image's text is `bimg-stb-MIT-or-Unlicense.txt`).

## Frame

- Lifetime: the manager and the renderer are made by the first `LoadEffect` (a game without effects pays nothing) and go
  in `Context::shutdown` before bgfx (`effekseer::ShutdownDevice`). Effects are loaded on demand, when a script plays
  them, and kept until unloaded; nothing is preloaded.
- `Update(frames, seconds)`: Effekseer advances the frames the game's clock gives (`libs/effects`) in whole-frame steps, the
  materials' time the seconds, and the finished texture copies are swapped in.
- `Draw(view, projection)` (the `Effects` entity's realize, on land at the place of the game's own particles, after every model): a fresh view on
  the game's current render target and viewport (`Device::effects_view`), after the opaque scene and whatever the game
  drew before it, before the interface. The draws test against the scene's depth (less or equal) and write it only where
  the effect's node says so; they blend into the game picture and go through the post chain with the rest of the
  scene. The projection is the scene's D3D projection in the backend's clip space (`effects::BackendProjection`, the
  same as the fx world passes); a bottom-left-origin target flips Y, so culling swaps its winding (`mirror_winding`).
- Light: lit nodes take the scene's light each frame as Caribbean Legend's engine hands it to its effect renderer: the
  direction the light travels, from the sun or the moon (its six-way smoke materials face the light by negating it),
  the direct light's colour and the sky's fill (`environment::State` `light_color`, `fill_color` x `fill_intensity`),
  each clipped to 1, without the exposure and without the surfaces' scale (`surface_scale`). The effects `SetNightAmbient` lists (the game's
  `_smoke_lighting`) play on a layer of their own and are drawn in a second pass whose fill is scaled by the night
  scale, blended to 1 by the sky's daylight (`twilight`); indoors it is 1.
- Not drawn, reported by name per effect when it loads: distortion nodes (no copy of the scene behind them), nodes
  whose material was refused (of every kind, models included: Effekseer itself would draw them as plain unlit nodes
  without their textures), GPU particle nodes; soft particles, the materials' depth fade included, are drawn with hard
  edges (no copy of the scene depth) and sounds are not played.
- Every colour fragment shader, efkbgfx's and the materials', ends in `efkSceneOut` (`shaders/efk_scene_out.sh`). In
  a scene lit by its hours an effect's colour is light times the scene's exposure, in the picture's encoding
  (`fx_scene_out.sh` `fxSceneLight`): Caribbean Legend's engine draws its effects into its linear half-float scene and
  never turns on Effekseer's gamma handling (`MaintainGammaColorInLinearColorSpace`), so their colours are not squared
  as display colours are. Elsewhere the colour is written as it is. The uniform takes the device's value for the
  effects' view (efkbgfx `SetSceneOut`).

## Materials

A material (`.efkmat`: parameters and Effekseer's generic node code) is made into shaders when the first effect that
names it loads (`src/effekseer/materials.hpp`, `material_compiler.hpp`), as Effekseer's own renderers do: nothing is
compiled for materials no effect loads. On a texture worker, Effekseer's GLSL generator writes the GLSL ES 3.0 of the
sprite program (sprites, ribbons, rings, tracks) and of the model program (10 instances a draw). The text is fitted to
bgfx (attribute names, highp throughout, the colour through `efkSceneOut`) and parsed and linked by glslang; on Vulkan
glslang makes the SPIR-V, with each stage's uniforms in one block at the offsets of Effekseer's constant buffers
(`EffekseerRenderer::MaterialShaderParameterGenerator`) and each sampler split into texture and sampler in bgfx's
binding layout. The result is bgfx's shader container (version 14), the stage's uniform table included; efkbgfx makes
the program (`CreateMaterialShader`) on the game thread. Until then the material's nodes are not drawn, never drawn
otherwise. Time, camera, scene light, the node's colour and parameters reach the program as in Effekseer's GL renderer.

The four containers are kept in the texture cache directory (`DerivedDataShape` "EFKMAT", key: the file's bytes, the
backend, `kMaterialCompilerVersion` and `MaterialCompilerInputs()`: the scene-output text, the generator's and
glslang's pins, bgfx's API version); a later load reads them on the worker. An entry whose header, size or checksum
does not match is removed and the material compiled again (logged). Refused, logged once with the material and the
reason: a lit shading model, refraction, custom data, gradient parameters, texture indices that are not 0..n-1, a
texture or parameter name that is not an identifier of at most 64 characters, code over 8 KiB or asking for a GLSL
extension, a generated stage glslang refuses, a loop other than GLSL ES 1.00's (a constant-initialised index compared
with a constant: the only loops the generator writes), a global of the linked stages that the containers do not
declare (a uniform, block, sampler, input or output hidden after other text on a line). `FRAGCOLOR` is the generator's
macro of the fragment stage, so code a material keeps to that stage with `#ifdef FRAGCOLOR` is drawn. A shader the
OpenGL ES driver refuses all the same, or a pipeline the Vulkan driver refuses, is logged with the material's name and
draws nothing. The frame work line counts the materials made ready (`efk_materials`, `efk_materials_cached`) and the
workers' milliseconds on them (`efk_material_ms`).

## Textures

An effect texture (PNG or TGA, or a DDS of BC7 blocks, decoded by bimg) is decoded once and made in the format of the GPU's tier for the
game's own DXT textures (`shim::compressed_2d_format`): BC1/BC3 on GPUs with S3TC, ETC2 RGB/RGBA elsewhere (alpha when
any texel is not opaque), with its whole mip chain (linear light), on a texture worker; until then it is drawn as RGBA8
without mips. The compressed copy is kept in the texture cache (key: the file's bytes and the tier), so a later load
reads it without decoding the image. On the RGBA8 tier (`texture_compression = rgba`, or a GPU with neither) the image
is uploaded with its chain at once. Effekseer shares a texture between the effects that name the same path; it goes
when the last of them does (a few updates after the unload, when the manager has removed their instances).
`GetStats()` counts the textures, their GPU bytes and where they came from.

## Checks

`tests/renderer_bgfx/effekseer_check.cpp` (on OpenGL ES and Vulkan) draws the samples of the pinned efkbgfx sources
through the shim with materials of its own written in the `.efkmat` layout, and compares pictures: Light.efk with a fixed
seed, its plain nodes' textures served transparent, gives its material nodes' green at a known size and centre (a matrix
or an offset at a wrong place moves it); a material that checks what it reads (each texture's colour, two parameters,
the camera position, the time, the vertex colour) stays green; material nodes without a material leave the same
picture as materials that draw nothing. One material per refusal is refused by name, the cache is read back and a
damaged entry rebuilt. `renderer_bgfx.effekseer_check.corpus` (and `.corpus.vulkan`) loads every effect of the
installed game in `$STORM_GAME_DIR`, waits until every material they name is compiled, then plays and draws each and
prints what it uses and its instances at its peak; not run without a game.
