# renderer_bgfx

The engine's only renderer: [bgfx](https://github.com/bkaradzic/bgfx), on OpenGL ES 3.0 or on Vulkan,
on Android and on the Linux development host alike.

- `cmake/bgfx_fetch.cmake` — bgfx, bx, bimg and bgfx.cmake at their pins (`engine/pins.json`); `cmake/bgfx_upstream.cmake`
  adds those targets with `patches/` applied (each patch starts with its reason; the configure fails when a
  patch does not apply or changes nothing). Everything that uses bgfx, bx or bimg links `storm_bgfx_runtime`
  (or `storm_bgfx`), never those targets, and never fetches bgfx itself. On Android `storm_bgfx_runtime` is
  `libbgfx.so`, shared by `libengine.so` and `libstorm_ui.so` so a process has exactly one bgfx
  (`tools/android/verify_engine.py` refuses a `libengine.so` with its own). Offline builds pass
  `-DFETCHCONTENT_SOURCE_DIR_STORM_{BGFX,BX,BIMG,BGFX_CMAKE}=<pinned checkout>` (bgfx patched).
  Licences: `third_party/licenses/{bgfx,bx,bimg}-BSD-2-Clause.txt`.
- `src/shim/` — the D3D9-shaped device behind `VRenderer` (src/libs/renderer/include/renderer.h); an
  unimplemented path logs a `[storm-bgfx] TRAP`.
- `shaders/` — fixed-function emulation, the blit and `include/storm_common.sh`; `shaders/ports/` +
  `src/shim/ports.cpp` — hand ports of the vs_1_1/ps_1_x shaders used by `src/techniques`, looked up by
  `<fx base name>_<shader name>` (unknown keys are logged and their draws skipped).
- `include/storm/render/frame_owner.hpp` — the frame owner contract (the header is the documentation).
- `src/texture/` — GPU copies of the game's DXT textures with rebuilt mip chains, made in the background
  with an on-device cache; the tier (bc / etc2 / rgba8) is chosen per GPU and logged. The textures come from
  `.tx` files or, told apart by their first bytes, DDS (BC1-4 and BC7, read by bimg) and TXX files
  (`src/texture/core/texture_file.hpp`); other DDS formats are refused with the file named. BC4 (one channel, read
  in `.r`) is not transcoded: it is uploaded as it is on the bc tier of a GPU that samples BC4, and decoded to R8
  everywhere else (OpenGL ES 3.0 has no BC4; R8 is lossless and needs no encode). BC7 is transcoded like DXT: to BC3
  on the bc tier, to ETC2 on the etc2 one.
- `fx/` — optional effects package ([fx/README.md](fx/README.md)), driven by `src/effects/`.
- `effekseer/` — Effekseer effects at their pins, drawn into the game's scene after its opaque geometry
  ([effekseer/README.md](effekseer/README.md)), driven by `src/effekseer/`.
- `host-tools/` — builds only the host `shaderc` from the same pin.

## Backends

`render_backend = auto | gles | vulkan` in engine.ini (debuggable Android builds: the graphics setting,
0 / 1 / 2). `auto` (default) takes Vulkan when the device has Vulkan 1.1 with `VK_KHR_swapchain` and
`VK_KHR_maintenance1`, a hardware GPU, ETC2 or BC textures, is not on `VulkanDenied`
(`src/shim/backend_select.cpp`) and has no recorded Vulkan crash, and when `bgfx::init` and the backend
self-test pass. Otherwise the device runs OpenGL ES; every start logs one line
`render backend: ...: <reason>` that the diagnostics export and the graphics settings show.

A process that died during the Vulkan start leaves `<state>/RenderBackend/vulkan-running.txt` (the device's state
directory, `fs::GetDeviceStatePath`, which a cache clear leaves: the record is a fact about the device); the next start
records it (`vulkan-crashed.txt`) and that device and driver run OpenGL ES until the driver changes. A marker left
by a process the system ended for another reason (killed for memory, stopped: the app's exit history,
`GameActivity.getPreviousExit`) is no crash. A bgfx FATAL on Vulkan later in the run (`ProgramCache::fatal`: an error line in error.log, then
the abort) is recorded the same way (`Context::vulkan_failed`); so is a pipeline of one of the engine's own programs
that the driver refuses. Only a program made from game data, an effect material's, is left out instead
(`ProgramCache::program_refused`: logged once, its draws not drawn).

`VulkanDenied` lists drivers that pass every check above and still break the game, by driver build, each with the
evidence it logs (`kDeniedDrivers` in `src/shim/backend_select.cpp`): every Imagination (PowerVR) driver for now.
`auto` runs OpenGL ES there and logs the reason as a warning; `render_backend = vulkan` still takes Vulkan.

Developer keys in engine.ini: `render_backend_self_test = fail` (tests the fallback),
`missing_texture_look = neutral | loud` (stand-in for a failed texture; loud is the default on the host and in
debuggable builds), `vulkan_async_pipelines = 0` (create every Vulkan pipeline on the render thread),
`texture_compression`, `texture_cache_mb` (the size of the cache on disk; without it 3 GiB on Android, elsewhere a
tenth of the disk's free space, from 3 to 16 GiB).

Every depth + stencil target (the scene's depth, the sea's backdrop, the effects' self-test, the interface layers) has
the format of `render::DepthStencilFormat()` (`include/storm/render/depth_stencil.hpp`): D24S8, or D32FS8 on a Vulkan
device that renders to no D24S8 (Xclipse). The `bgfx renderer=` line logs it (`depth_stencil=`); the host checks
`renderer_bgfx.*.no_d24s8` run as such a device.

On Vulkan a multisampled target is resolved by its own render pass (`patches/bgfx-vulkan-resolve-in-pass.patch`),
the depth of the scaled scene too where the device has `VK_KHR_depth_stencil_resolve` or Vulkan 1.2 (render pass 2,
sample 0); otherwise bgfx resolves that depth in a pass of its own when the scene's frame buffer is left. The first
scaled scene logs which (`effects: the scaled scene's depth is resolved ...`, a warning for the pass of its own);
`STORM_VK_DEPTH_RESOLVE_IN_PASS=0` in the environment at start takes the pass of its own (its host check). OpenGL ES
blits the multisampled depth into the texture when the frame buffer is left.

The host checks `tests/renderer_bgfx` run every check that draws on OpenGL ES and again on Vulkan
(`renderer_bgfx.<check>.vulkan`, `STORM_CHECK_BACKEND=vulkan`; not run where the host has no Vulkan device).

## Threads

bgfx runs multithreaded: the game thread records a frame, `bgfx::frame()` (only in `Context::run_frame`)
hands it to the render thread, which executes the backend and presents after `bgfx::frame()` returned.

- No GL or EGL call outside bgfx; driver facts come from `shim::Context::gl_info()`.
- `bgfx::makeRef` without a release function only for data that lives as long as the program; otherwise
  `bgfx::copy` or a release callback (runs on the render thread). A pointer given to `bgfx::read` stays valid
  until `bgfx::frame()` has returned the frame number `bgfx::read` gave.
- bgfx's callbacks and the present function run on the render thread.
- `render_thread = 0` keeps bgfx on the game thread, `render_overlap = 0 / 1` forces the pacing choice
  (engine.ini or the debug graphics settings; for measurements).

## Building

The configure step builds the pin's host `shaderc` once per machine into `~/.cache/storm-deps/shaderc-<key>`
(`-DSTORM_SHADERC=<binary>` overrides it). Shader compiles go through `cmake/shaderc_cache.py`, a
content-addressed cache shared by all build directories (`~/.cache/storm-deps/shader-cache`;
`STORM_SHADER_CACHE` moves it, `STORM_NO_SHADER_CACHE="<reason>"` turns it off; statistics in
`<build dir>/shader-cache-stats.log`). Host:

```sh
cmake -S . -B build/host -G Ninja
ninja -C build/host engine
```

Android (`tools/android/ci_engine.sh` does this):

```sh
cmake -S . -B build/android -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/android-arm64.cmake \
  -DSTORM_ANDROID_NDK=... -DSTORM_ANDROID_DEPS=...
ninja -C build/android engine
```

Texture tests: `-DSTORM_BGFX_BUILD_TESTS=ON` (`storm_texture_tests`, `storm_eac_encoder_tests`,
`storm_texture_file_tests`; the last also parses every DDS and TXX file of an installed game named by
`$STORM_GAME_DIR`, `storm_texture_file_tests --corpus`, and is reported as not run without one).

## Writing shaders

`storm_bgfx_embed_shaders` (`cmake/storm_shaders.cmake`) compiles every `shaders/*.sc` and `shaders/ports/*.sc`
at build time twice, for OpenGL ES (`300_es`) and Vulkan (`spirv`), and embeds the blobs (`<name>`,
`<name>_spv`); nothing is compiled at run time and no shader files ship in the APK.

- The SPIR-V build compiles the sources as HLSL: stage inputs and outputs (`v_*`, `a_*`, `gl_Position`, ...)
  exist in `main()` only, and globals cannot be written. Pass what a helper needs as parameters or use a
  macro expanded in `main()`.
- Everything must be highp: `cmake/shader_precision_check.py` fails the build otherwise.
- Matrices are D3D row-vector matrices uploaded as they are: multiply `vector * matrix`. vs_1_1 ports output
  D3D clip space and apply the shim's clip-space fix-up matrix themselves.
- `D3DCOLOR` vertex colours arrive as B,G,R,A bytes: swizzle with `D3DCOLOR_TO_RGBA`.

## Known limits

- 5 fixed-function texture stages (`kFfStages`).
- 1 user clip plane, emulated with `discard` in the fragment shader.
- `D3DTEXF_NONE` as a mip filter is not emulated (sampled like `D3DTEXF_POINT`).
- The game may use views `0..223` per frame (`kGameViewEnd`); later passes reuse the last view
  and the overflow is logged once.

## Effects (`src/effects`)

`effects::Host` owns the settings, feeds the `fx/` passes their per-frame inputs and answers the shim's questions
per draw. The notes below are the design of each part; the headers keep what each class owns.

### Lighting (`lighting.hpp`)

The shim asks `Lighting::prepare()` which program variant a fixed-function draw uses and which of its vertex-lighting
terms move to the fragment shader (`fx_lighting.sh`, `fx_coverage.sh`), then calls `submit()` before `bgfx::submit`.

- Lit draws (D3DRS_LIGHTING on, vertex normals, not pre-transformed) take `vs_ff_lit` and a lit family. The first
  enabled directional light is the sun (per pixel with `kLightingPerPixel`), the global ambient becomes the hemisphere
  (`kLightingHemisphere`), and the strongest point and spot lights up to the budget (4 / 8) are evaluated per pixel
  (`kLightingPoint`); the rest stay in the vertex sum, so no light is lost.
- Baked draws (lighting off, vertex normals: the location's static models with baked colours) get the dynamic lights
  the engine reports (carried lanterns) and a baked family; without any of these effects the legacy program draws
  them.
- Program families: each lit or baked program compiles only the blocks of `ff_fragment.sh` its family names (lamps, AO
  volume, town wall, rain). One table, `shaders/ff_programs.cmake`, defines the families and the specular, relief and
  sun shadow axes; CMake compiles the programs from it and generates their C++ table (`effects/ff_programs.hpp` in the
  build tree, `cmake/ff_program_table.cmake`). `ChooseProgram` gives a draw the program of the narrowest family that
  holds all it receives.
- Specialised programs: the same table lists stage setups (the D3D stage state the shim reads into `FfStages`) and
  programs compiled for one of them, the general program's source with the setup's operations and arguments as
  constants (`ff_stages.sh` `FF_SETUP`), so the stage interpreter folds away; indoors a baked one may be of an interior
  kind without the sun shadow, town wall and rain blocks. A draw whose stages equal a setup's takes its program (plain
  draws in `Device::choose_program`, lit and baked ones through `ChooseProgram`). `fx_ff_specialised=0` turns them all
  off.
- Flash lights of shots and explosions (`fx::FlashLights`) are per pixel only and cast no shadow; lit draws give them
  up to half of their point budget.
- Lamps (`lamp_shadows.hpp`, below) relight lit and baked draws into the game picture; a lit draw's D3D point lights
  that are such lamps leave its sums. Lit draws of an interior take their ambient from the room light.
- A game's own material takes its own programs (Materials, below).
- The material comes from the technique the renderer executes: `Animation*` is a character, `ShipSail*` / `ShipFlag`
  a sail (two-sided, translucent), `DLightModel` stone; lit draws without a technique are hulls, masts and deck
  objects.
- Relief (`kLightingNormalMap`): a draw whose stage 1 grey height texture, or else its stage 0 colour texture, has a
  derived normal map uses `FX_LIGHT_NORMALMAP` with the map at stage 14; lit draws perturb the normal, baked ones scale
  their colour. Characters take it with `Settings::character_relief`, faded out on skin and hair by the vertices' skin
  weight; their parallax is shallow and has no self-shadow. A relief map that follows stage 0 and has a height takes
  `FX_LIGHT_PARALLAX` with the height at stage 7. A game's own normal map for a legacy technique's lit draws
  (`render::SetEffectsGameRelief`: Caribbean Legend's texture library sail preset, one relief of seams and reef band
  that fits every ship's sail picture) takes the relief's place on stage 0's coordinates at full strength, without
  parallax; it costs no unit (14, which sails never take otherwise: their class has no derived relief).
- Sun shadows (`shadows.hpp`): lit draws into the game picture receive both layers; surfaces with their own static
  light (lightmapped and baked ground, decks) take a moving caster's shadow from the dynamic layer alone
  (`FfDraw::ground`). What casts is decided by the published shadow volumes (`shadow_casters.hpp`), not here. The
  static layer's tiles hold the place's still geometry and, on land on «Высокая», its foliage trees
  (`render::SetEffectsFoliageCasters`: their coarsest mesh level, the cards cut by their alpha).
- Alpha to coverage: alpha-tested, non-blended draws into a multisampled target use
  `BGFX_STATE_BLEND_ALPHA_TO_COVERAGE` and `fxCoverageAlpha()` instead of the discard.
- An alpha test that cannot fail is no alpha test (`Device::alpha_test_discards`): the game draws all location models
  with it, most with fully opaque textures and vertex alpha. When every stage alpha is 1 (opaque textures, checked
  when the game file is loaded; vertex, material and texture-factor alpha) the draw takes the opaque twin, without
  the discard or alpha to coverage, so early depth and a tile GPU's hidden-surface removal stay on.
- Wet surfaces (`environment::State::wetness`, `ff_wet.sh`): in and after the rain, outdoor lit and baked draws (not
  characters or sails) get wet where the visibility volume shows the sky above them; the wet gloss drives the
  highlights, so wet baked draws take the specular variant.
- Puddles (`ff_puddle.sh`): one look for every game. The bed is a game's puddle mesh's mask where it has them
  (Materials, below; with the wet surfaces, «Средняя» and «Высокая») and the relief's hollows below 40 % of its depth
  on flat ground where it has none (with the height maps, «Высокая»). Caribbean Legend's growth: water where the bed passes a threshold falling from 1 to 0.01
  as wetness^0.65 rises, a soaked ring 0.045 wide outside it; the water lies over the ground as near-black at 70 %,
  the ring as black at 45 %, the water's roughness 0.02, and while it rains two layers of drops' rings stir it
  (`u_fxWet[1].w` real seconds wrapped at `kRippleSeconds`, over which every rate repeats). Cost: the rings (two
  cells' hash, ring and fade) only in the pixels under water, about 50 ALU there.
- Wind (`ff_sway.sh`, `render::SetEffectsSway`): the lit programs that are not skinned bend the vertices of plants and
  tents along the environment's wind (its direction, `environment::WindStrength` of its speed, the gusts' gain). A
  game's marks: a material's `animation` `plant` (vertex colour R or
  G a palm's or tree's moving part, B a shrub's, the second texture coordinates' v how far up the leaf; a slow swing
  that leans and quickens in a strong wind, the leaves fluttering along their normals) or `tent` (R the cloth, B its
  hanging edge, waving along the normals); every preset. The foliage's instanced trees (`Kind::Foliage`, the same
  wind): in the tree's own frame each leaf card turns about a tilted axis of its own through its anchor (the mesh's
  third texture coordinates; what grows on a wall or in a pot indoors stands still), and the tree leans along the wind by its height squared with slow gusts, two slow waves
  along and across the wind and a short fast ripple running through it, the normal following the move to first order,
  the detail fading out by the game's `detail_distance` (islands: all motion by `island_animation_distance`); the gains are `foliage.json`'s. A marked object is two-sided, as Caribbean Legend draws its
  animated objects: GEOM turns culling off for it (`GEOS::SURFACE::two_sided`) and the material program lights a back
  face as the side the viewer sees (its normal flipped by the triangle's facing). A game without marks (`Settings::sway_guess`, the graphics
  option `vegetation_sway`, off by default): GEOM marks an object whose material has a plant's texture
  (`geometry::VegetationTexture`, by name) and the renderer bends it by its height above the object's lowest point,
  its top at most a fiftieth of its height (0.3 m); such baked geometry takes the baked variant. On «Каждому своё»'s
  location models the rule takes 14 textures (273 model files): the 12 plants' (treepalms, leafpalms, palm2,
  palmssprites, trees, ferns, flora2, flowers, leaves, leaves1, res_listik, sugarcaneu2) and two others (tree1, bark;
  kanion_leaf, a file the game lacks); it leaves out the backdrops (back_jungle, back_plants, backjungleu1), the
  water's and the caves' plants (underwaterplantsu1, algae1, rootsu1) and the mixed atlas flnd. An object of a
  location model holds many plants, so the lowest point is the object's: a plant on a slope bends a little at its
  foot. The shadows stay still (the casters are the still geometry's). Cost: a uniform branch per vertex of every lit
  draw; about 40 ALU per vertex of a bending draw.
- Aerial perspective (`kLightingAerial`): every fixed-function draw whose fog is the game's exp fog takes fog mode 5
  (`fx_aerial.sh`); draws with a ported vertex shader keep the fixed-function fog (reported once), and without weather
  (interiors) the game's fog stays.
- Cube-mapped draws (`fs_ff_cube*`) have no lighting or coverage variant: they keep the legacy path, reported once.
- Instances (`include/storm/render/instances.hpp`, `src/shim/instances.cpp`): a caller sets `render::SetEffectsInstances`
  around its draws and each draw is repeated once per record of an `InstanceBuffer` (a CPU list, its GPU copy made
  again after a lost device) through bgfx instancing. The draw is otherwise an ordinary lit draw (its program family,
  shadows received, fog, coverage); its lights are chosen for the instances' sphere, not its vertices. Only the lit
  vertex shader has instanced variants (`ff_instances.sh`): `vs_ff_lit_impostor`, a camera-facing quad per record
  showing the atlas view nearest the camera's azimuth, and `vs_ff_lit_foliage`, the draw's mesh placed by each record, the rows of any
  affine transform (tilted, stretched, mirrored: the caller then draws without culling).
  Each record is drawn within a band of distances (`render::InstanceBand`) and cross-fades past its edges by
  screen-space dither into the neighbouring band (the material program drops the pixels of the other level through
  the alpha test or the coverage; outside the band the vertices collapse). Instanced draws cast no shadow and stay out
  of the sea's  backdrop. User: the foliage (`src/libs/foliage`).

### Materials (`render::EffectsSurfaceMaterial`, `shaders/fs_ff_pbr.sc`)

A game that ships its own texture maps (Caribbean Legend; core's game profile) draws every object of its models with a
material: its entry of the material file beside the model (`<model>.json`, `scene_data::ModelSidecar`, read by the
geometry), or the default one, matte and without metal, as the game's own engine draws an object without an entry. The
geometry sets it before the object's draws (`GEOM_SERVICE::SetSurface`) and clears it after the model's; keys the
material programs do not draw are named once a session (`materials: <key> is not drawn`), maps that cannot be loaded
once each.

- Programs: the families `pbr`, `pbr_lamps`, `pbr_interior` (and those named below) of `shaders/ff_programs.cmake`, on every preset (their own
  entry, never chosen for another draw). They take the lit programs' light: the sun with its shadow, the point lights
  per pixel (at least four on «Низкая», where no vertex sum keeps the others), the place's lamps with theirs, the
  hemisphere (flat on «Низкая») and the AO and visibility volumes (indoors the visibility volume on every preset: there
  it alone keeps the sun out, and until it is there a room has no sun). Lambert diffuse and Cook-Torrance highlights (GGX,
  Smith-Schlick, Schlick's Fresnel at N.V; Karis 2013) fading out towards roughness 1 as the materials were authored;
  the ambient's reflection is the hemisphere along the reflected ray through Karis's analytic split-sum fit (2014). With
  `Settings::material_maps` («Средняя», «Высокая») the normal map leans the normal (`fxPerturbNormal`, a frame from the
  screen derivatives: the models have no tangents); without it, colour, metal, occlusion and emission only.
- Units: 0 the albedo (stage 0), 1 the baked light on the second texture coordinates (stage 1, a map made for the old
  engine's modulate-2x: as Caribbean Legend, its texel decoded as colour times 5, its camera's ao_factor, multiplies
  all four channels of the albedo), 2 the emission (`fx::kEmissionStage`: stage 2's unit, which a material's
  draw does not read), 7 the rma map (R roughness, G metal, B occlusion of the ambient) and 14 the normal map: the units
  of the generated material and relief maps, which a game that ships its own never has. A material with
  `vertex_occlusion` multiplies the ambient's occlusion by the second texture coordinates' u (a tree's own). The technique's stage
  operations do not apply.
- The sampler units of the material families (GLES 3.0 guarantees 16; all are taken in some variant, so a new map
  shares a unit only where the families that hold it cannot meet):

  | Unit | plain (`pbr*`) | layered (`pbr_layer*`) | painted (`pbr_paint*`) |
  | --- | --- | --- | --- |
  | 0 | albedo | the base's albedo | - (the placeholder: not read) |
  | 1 | stage 1 (baked light) | the layer mask | stage 1 (baked light) |
  | 2 | emission | the layers' albedo array | the slots' and roads' colour array |
  | 3 | the puddle's mask (WET) | the layers' rma array | the slots' and roads' normal array |
  | 4 | the puddle's normal map (WET) | the layers' normal array | - |
  | 5 | the visibility volume | same | same |
  | 6 | the point lights' aggregate | same | same |
  | 7 | rma map | the base's rma map | - |
  | 8 | outdoor surface data (`s_fxSurfaceData`); a room's light in the interior families | same | same |
  | 9, 10, 11 | the lamps' grid and shadow faces (LAMPS) | same | same |
  | 12 | caustics (the AO volume rides on unit 5 with the visibility) | same | same |
  | 13 | the bone palette (skinned) | the model's own stage 1 | - |
  | 14 | normal map | the base's normal map | - |
  | 15 | the sun's shadow map | same | same |
- Terrain blending (Caribbean Legend's `terrain_blending`; «Высокая», `Settings::terrain_blending`): an object marked
  to blend (rocks, stumps, props) takes the colour, roughness and occlusion of the ground it meets, within `height` metres of it
  (varied by `noise`, value noise at 5 per metre), down to `depth` under it, at most `strength`, keeping its own
  luminance by `preserve_luminance`; its normal fades towards its surface there. The ground is location geometry
  (`scene_data::TerrainSource`: `terrain_blending_source`, else a model under a `locations` folder; never a blending
  object). Where theirs searches the ground's nearest triangle per pixel (storage buffers), ours reads the ground's clip
  seen from above (`effects/terrain_clip.hpp`, a 48 m RGBA8 3-layer array around the camera, re-baked as a shadow
  volume of the ground draws, still or not, in pre-game view 7 when the camera leaves its middle: 0.17-0.19 ms of GPU
  a bake on a desktop RTX 5070 Ti, Vulkan, all in one frame every 12 m walked, a spike «Средняя» does without): the
  distance is the height above the ground under the pixel, a
  steep side is unfolded onto the ground. The colour is the ground's as drawn, times its own stage 1: the
  game's own ground colour omits it, and Basse-Terre's ground, whose stage 1 halves it, would give every foot twice
  the ground's brightness. Not taken: a cliff's side (only the top is seen from above), a
  ground under another one (a roof over a rock's foot), the ground's normal maps (coarser than a clip texel). Families
  `pbr_terrain`, `pbr_terrain_lamps` (block TERRAIN, the clip at unit 13): plain static materials only; a layered or
  skinned blending material is named once at load and keeps its foot.
- Rivers (`EffectsSurfaceMaterial::river`; a material file's `"animation": "river"`; family `pbr_river`, block RIVER,
  `ff_river.sh`; every preset, outdoors): a strip of water without textures, drawn blended from both sides. Its vertices
  carry the flow: the first texture coordinates run across it and downstream, the second hold its kind (river, fall,
  pond), its speed and optionally its own colour, the vertex colour the foam, the ripples and the opacity. Ripples and a
  fall's strands are value noise carried downstream (it repeats every 64 cells, so the clock wraps without a jump) and
  fade where they are finer than a pixel. A plain strip, without those numbers and without a colour texture of its own
  (none, or the modelling tool's test pattern: the ditch of Saint-Pierre, San Juan, Isla Mona), runs the way it descends
  at one speed (`river_flow`). The light is the materials' own. Not drawn: the bottom bent by the water, its
  caustics and the foam where the banks touch it (they need the scene's depth behind the surface). The same key on a
  model whose vertices carry no flow (a textured fall, a fountain) changes nothing: it keeps its textures.
- Packed maps (a material file's `"material_packing": "aa_nrm"`, `EffectsSurfaceMaterial::packed_normal`): no rma map;
  the normal map holds the normal's x, y in R, G, the roughness in B and the metal in A, the albedo's alpha the
  occlusion (`render::DeclareOcclusionAlpha`: no pass cuts or tests by it), and the material is opaque.
- An atlas albedo (`albedo_texture` with `uv_region`: a canopy's cloth, a painting): the geometry binds that texture as
  stage 0 and `EffectsSurfaceMaterial::albedo_uv` (u_fxPbr[5]) maps the first texture coordinates into its region for
  the albedo only; the normal, rma and emission maps keep the model's coordinates, as in Caribbean Legend.
- The sea's wetness (a game's fft_shore_wetness_* and characters_wetness_*, handed over by the sea in a location,
  `render::EffectsSeaFrame`): a material marked `shore_wetness` is wet where the history of the water's contact settles
  at the still level (u_fxPbr[6..7]); a character's material marked `characters_wetness` is wet at 32 heights from its
  feet up as the water it stood in rose and fell (`render::SetEffectsCharacterWater`, the history kept per character in
  `Lighting`; u_fxCharWet). Wet darkens the albedo by exp2(-2 darkening wet) and lowers the roughness, as Caribbean
  Legend's engine does. Where the sea's height is drawn (below) the shore keeps a history instead
  (`effects/shore_wetness.hpp`): on the height's own texels, the wetness at sixteen heights above the still level (0
  to 1.08 m, the game's highest surf profile height plus its contact edge, 7 cm apart: the band above the waterline
  goes from wet to dry within 15 cm), one per channel of eight RGBA16F array layers (four of the darkening, four of
  the film), rises where the water reaches each height (the still level's under the land, none beyond the place's
  shore field) and dries over the game's
  times, into one of two arrays in turn (two views of their own ahead of the scene) once the frames' game seconds add
  up to a step a half float dries by. The outdoor material families read the last one at unit 8 (`s_fxSurfaceData`,
  `Lighting::bind_surface_data`; u_fxPbr[8]) between the two heights nearest the pixel, on a cubic B-spline of its
  texels (bilinear drew the wet edge's texel steps as scallops); above the top height none.
- Colour and data: the albedo and the emission are colour (squared: the targets' gamma 2.0); normal and rma maps are
  numbers (`render::DeclareMaterialMap`): their rebuilt mips are plain averages (`texture::TexelSpace::Data`, its own
  cache key), whatever the file's header says; the GPU format is the transcode tier's as for every texture.
- Layered materials (`layer_material`: a town's or a jungle's ground, `render::EffectsLayerSet`,
  `effects/layer_arrays.hpp`): the families `pbr_layer`, `pbr_layer_lamps` and `pbr_layer_interior`. The base (stage 0's
  texture and the material's rma and normal maps, `base_tiling` times the first texture coordinates) and three layers r,
  g, b (each its albedo, rma and normal map at its own tiling) are blended by the mask's R, G, B on the models' second
  texture coordinates (their unique layout over the whole place, where Caribbean Legend reads the mask; a draw whose
  stage 1 does not pass them plainly is drawn as its base, with an ERROR): b over g over r over the base, each by its
  weight; the normal is the blended map's at `normal_strength`. The model's own stage 1 multiplies the blend as on
  every material (Caribbean Legend's grounds mostly carry a flat grey there, which darkens them to half). Units: 1 the
  mask (in place of stage 1, which moves to 13: `fx::kLayerStage1Stage`, the bone palette's unit, which a static
  ground never reads), 2-4 the arrays of the layers' albedo, rma
  and normal maps (in place of the emission, which a layered material does not draw, and of the stages' fades, which the
  material programs do not read). Fetches per pixel: 9 on «Низкая» (mask, base and three layers of albedo and rma), 13
  with the normal maps. A layer whose rma or normal map is missing takes the base's there; without the base's map the
  layers' are not read either.
- Layer arrays: per kind one 2D texture array of the three layers, made from the game files by a texture worker the
  first time a draw needs it (the normal maps' only with `material_maps`), kept in the cache directory (key: the
  files' contents, the kind, the size, the format) and counted as the scene reveal's product `layer arrays` until
  drawable. Size: the largest layer's, at most 2048 (`EffectsLayerSet::kMaxSide`) halved per top level the texture
  quality skips; a smaller layer is resampled up (wrapping), a larger one takes its own mip of that size. Format: the
  transcode tier's RGB format (BC1, or ETC2 RGB8 without S3TC; a BC1 level of the array's size is kept as it is),
  the chain rebuilt as numbers for rma and normal maps; on a GPU with neither, or without texture arrays, the layered
  materials draw their base (an ERROR says so). A layer file the game does not have is named once by the geometry and
  its layer drawn from the base. Models of the same layers share one set.
- Painted ground (`render::EffectsPaintedGround`, `effects/painted_ground.hpp`, `shaders/include/ff_painted.sh`): the
  ground and roads a location's folder paints over its models (`terrain-paint.json`, `spline-roads.json`; read by
  `scene_data`, made into a mesh by `src/libs/geometry/painted_ground`, whose objects replace the model's in the picture;
  its shadows, collision and occlusion keep the model's own triangles). Families `pbr_paint`, `pbr_paint_lamps` and
  `pbr_paint_interior`, with the vertex program `vs_ff_lit_painted`. A vertex (`render::PaintedVertex`) names the four
  slots of its triangle and their weights, and up to two roads, so a ground is one draw however many palettes and roads it
  has. A slot's colour counts by its weight times two to the power of its height (the colour map's alpha about the
  middle, times the file's strength). Slots lie on the model's texture coordinates, on the world seen from above, or on
  the two of the world's planes the surface faces most (the third plane's share is taken off all three, so a plane comes
  and goes at no weight). A road's colour covers what lies under it by its mask and its edge's fade; the upper road over the
  lower.
  Two arrays of one layer per slot and road, made as the layered materials' (above) at up to 1024: the colour with the
  height or the edge mask in alpha, and the normal's x and y, the roughness and the occlusion. Their format has an alpha
  (BC3 or ETC2 RGBA8); alpha is a number of its own and does not weigh in the colour's mips.
  Reads per pixel: a slot of no weight is not read, a slot's normal map only for a share over 2 %; 2 for a slot on the
  model's coordinates or from above, 4 on the world's planes, 2 for a road: at most 16 and 4 for the roads. The maps hold
  the occlusion, so the AO volume is not taken on top; the contact occlusion outdoors is. Left out: the depth the game
  gives its slots by marching their height (a march reads every slot's height at each step, tens of reads a pixel on the picture's largest surface). A map that cannot
  be read leaves the model's own material and is an ERROR.
- Light and exposure: the scene environment's (`environment::State`, render::SetSceneEnvironment): its direct light as surfaces take it (`environment::SurfaceLight`),
  the sky's fill above and the ground's below, linear in scene units, plus the emission times its factor; the sum times
  its exposure is compressed into the 8-bit target by the inverse of the composite's expansion (`fx_scene_out.sh`
  `fxSceneCompress`). Where the post chain takes the scene with a game's camera (`Device::scene_out` y,
  `Host::draws_camera`) the scale is by the brightest channel (`fx_camera_range.sh`): any light up to 16, the end of
  the camera's table, comes back with its hue. Elsewhere it is by the luminance (`fx_tonemap.sh` `fxCompressHdr`): up
  to a luminance of 3, less for a coloured light, which past that keeps its hue at the picture's white; on «Низкая» (no
  post chain) that compression is the tone curve. The device's fog colour and the light the sea's foam takes from the reflection
  stay in the luminance's range and are carried over where the scene is in the camera's (`fxSceneFromTone`,
  `fxSceneToTone`).
- What a fragment that is not a material writes into the scene picture (`fx/shaders/include/fx_scene_out.sh`, one
  rule: the fixed-function family and the ports through `ff_finish.sh`, Effekseer): while the target is the
  scene of a game lit by its hours (`Device::scene_out`), its colour is a display colour whose square is light, written
  times the exposure and compressed as the materials write; the fixed-function device's lights come in scene units
  for it. A draw that adds (halos, Effekseer's Add, a fixed-function blend with a destination factor of one) is a
  screen where the scene is in the camera's range (`fxSceneAdded`, `Device::screens_scene`): near white one step of
  that picture is a great deal of light, so a plain addition turns a warm glow over a lit wall white-yellow. It
  approximates the sum of the lights (the original adds in a half-float target) and costs no pass and no format. Elsewhere, and for a game lit by its scripts' weather, the colour is written as it is.
- Grass of a game lit by its hours: the grass port's draws into its scene take the port's lit pair
  (`shim::ShaderPort::lit_vertex` / `lit_fragment`, `Lighting::prepare_port`; `vs_port_grass_lit.sc`, `fs_port_grass.sc`)
  instead of the grass technique's fixed-function stages: lit as Caribbean Legend lights its grass cards, the albedo
  times the sun on the clump's normal (the up tilted 0.3 towards the card's normal) with the sun's shadow, plus the
  scene's sky and ground fill on it, times the exposure, encoded and fogged as the materials are. The blade's alpha is cut at 180/255 and
  not blended (theirs; the technique's 80 and its blend stay for the fixed-function stages). The presets without
  the sun's maps take `fs_port_grass` (no shadow), the others `fs_port_grass_shadow`.
- Rain: with the wet surfaces (`Settings::wet_surfaces`) an outdoor material's roughness where the rain reaches
  (`ffWetAt`, as the wet surfaces above) is multiplied by Caribbean Legend's weather roughness, (2 - wetness) / 2 of
  the environment's wetness; characters and sails keep theirs. All four families hold the WET block for it.
- Puddle meshes (`puddle_material` with `puddle_mask_texture` and `puddle_normal_texture`): drawn blended over their
  ground, transparent when dry; the mask (R, first texture coordinates, through a square root as the game reads it)
  is the bed of the puddle look above, the normal map (second texture coordinates, at 5.5 and 9.35 times, drifting)
  the water's surface. Units 3 and 4 (`fx::kPuddleMaskStage`, `kPuddleNormalStage`: stages a material does not read).
  Two more fetches and the puddle look in their pixels only (a uniform branch elsewhere).
- Caustics under a place's water (a game's FFT caustics, in a location: `render::EffectsSeaFrame::caustics`, set by the
  sea each frame): the game's pattern (`Water_Caustics.dds`) where the sun refracted through a flat surface meets the
  water, two reads drifting apart (the second turned and smaller) over a slow warp, faded by the depth below the still
  level, times the sun's and the
  ambient's light again (`ff_caustics.sh`). Under a place's
  shallows (`EffectsCaustics::bed`, with or without the pattern) each channel of the sun's light dies out along its
  refracted ray and of the ambient's over the depth, and the caustics focus the sun's alone (`ffBedLight`); the lamps'
  light is left whole. Block CAUSTICS of every lit and pbr family, a flooded cave's too (a
  town's harbour is lit by its lamps: `lit_lamps`, `pbr_lamps`, `pbr_layer_lamps`; a lit draw, a character's legs or
  an object without a material, takes it on its per-pixel sun and ambient). Unit 12 is the
  caustics' pattern alone (a 2D sampler; `Lighting::bind_unit12`, a 1x1 placeholder when off): the AO volume of every
  place rides on the visibility's texture at unit 5, so a pier keeps both.
- The sea's height around the camera in a location (`render::EffectsSeaHeight`, asked for by the sea where its game
  wets the shore; `effects/sea_height.hpp`): at the sea's first draw of a frame, each point of a 129 x 129 grid fixed
  over a 64 m square on whole texels of the world finds, by four steps back along its error, the still point the
  choppy displacement carries onto it (as Caribbean Legend's shore wetness does) by the sea port's own surface code with
  that draw's registers and vertex textures (`vs_sea_height.sc`: `sea_surface.sh` with the shore), into a 256 x 256
  R16F target: each texel the surface's height above the still level, far below it where the place's shore field does
  not cover it. `Host::sea_height` hands out the square and the texture drawn this frame or the one before. A view of
  its own (Target lane, ahead of the scene). No R16F render target: none (logged once); the sea displaced on the CPU:
  none until its surface passed.

### Lamps (`lamp_shadows.hpp`)

The location's lamps (the static lights of `lights.ini` at its locators, with their flicker) relight it per pixel,
each with its own shadow maps. Candles of one fixture are merged; every lamp lights within its shape's radius
(`fx/light_falloff.hpp`), and its own fixture (`fx::FindFixtures`) casts no shadow of it. Neither does
what is within a small sphere round the flame (the candle, the glass of a lantern), and that sphere ends before the
nearest piece too wide for a fixture (`Fixture::clear`): a table top 10 cm under a candle, a wall behind a sconce
shadow whole, also where they are draws without collision (`EffectsLocationGeometry::loose_positions`). A draw whose material says it casts no
point lights' shadows (`EffectsSurfaceMaterial::point_shadow` false: Caribbean Legend's `"point_shadow": false`, which
every lamp fixture of that game carries) is drawn into no lamp face, of any lamp. The lamps that weigh most in the
picture, up to `Settings::lamp_shadows`, take a slot. A lamp's weight (`fx::LampScore`) is nearness and strength in
one number: score = E / max(d, reach / 2)² × room × (0.1 + 0.9 × view), where E is its light on a plane through it
(its strongest channel's gamma-space light summed over the disc of its reach), d its distance from the eye, room the
share of its lit sphere inside the room's box (interiors; 1 outdoors) and view the share inside the camera's pyramid;
a lamp whose light begins farther than 40 m weighs nothing. A merged fixture's E sums its members'. The tenth that
does not depend on where the camera looks keeps the lamps around the camera through its turns. A lamp takes a held
slot only when it weighs `fx::kLampTakeOver` (4) times the weakest holder (`fx::ChooseLamps`): each trade draws six
still faces again. In an interior rays from every lamp over the still geometry tell where its light gets
(`fx::SeeFromLamp`, once a place) and, a few a frame, whether the camera sees any of it; a lamp of which it sees
nothing, as those of the cellar under the hall, weighs `fx::kLampUnseen` of its weight. The same weight orders the room's plain lamps and the lights that move. Each slot holds:

- a row of six cube faces in two depth atlases (D24, else D32F) holding the hardware depth of each face's perspective
  projection. A face is 48 texels a side: a flame is not a point, its shadow is soft, and the filters, a few texels
  wide, blur a shadow over about a seventh of its distance from the lamp (3x3), that of a merged fixture over a quarter
  (5x5, `Settings::lamp_soft`: many flames side by side).
  The static atlas holds the still geometry around the lamp, drawn once when the lamp takes the slot (a
  few slots a frame), and the draws of the place's still models that are not in that geometry (furniture and crockery
  without collision, models loaded since; "Shadow casters" below): a lamp keeps each from the first frame it meets it
  and has its faces drawn again, two slots a frame, when one comes, shows another level of its mesh, goes or moves. The
  dynamic one holds what moves (characters and other lit draws within the lamp's reach, on screen or
  not), drawn only in frames that have such a caster. A light that moves keeps no such models: its faces are drawn
  again with every step. The faces that hold a caster this frame are a frame uniform
  (`u_fxLampFaces`): receivers read the dynamic atlas only there. A character takes none of it from a carried lantern:
  that light stands at the carrier's own body, whose arm and belt would throw their shadows over the rest of it;
- with `Settings::lamp_edges`, its edge maps: a filtered lookup read 9 (5x5) or 4 (3x3) taps of the still face
  although most of them answer "every texel passes" or "none does". The maps are an array of the faces' format, 6 x
  24 by rows x 48 texels, one layer per filter of the preset (the 5x5's with `lamp_soft`, then the 3x3's). A
  slot's row holds faces 0..2 over the first half of its height and 3..5 over the second; per 2 x 2 texels of a
  face (a cell) a pair of texels side by side: the nearest and the farthest depth of the texels the layer's filter
  reads for a point whose nearest texel corner is in the cell (the cell's own and three more on every side for the
  5x5, two for the 3x3), each two steps of a 24-bit depth on the safe side (a depth read as a float and stored
  again may round by one each way). One linearly filtered compare between the pair tells a receiver that every
  texel of its filter passes (1: the result is 1), none (0) or some (0.5: the filter runs); a filter whose taps all
  pass returns exactly 1 as well, so the frames are those without the maps. The maps are drawn from the still atlas
  (`fs_ff_lamp_edges.sc`) after a slot's faces, at most as many slots a frame as faces are drawn; a light that
  moves gets its when it stands still; until then `u_fxLampFaces[slot].y` is 0 and the filters run. They have no
  texture unit of their own (the lit programs use all sixteen): they take the sun map's in the draws that do not
  read the sun map, the others filter. A device is asked once whether a compare between two texels is their mean
  (`check_pair_read`): where it is not, or it has no such array, no maps are drawn and the log says so;
- its number in the lamp grid, a small 3D texture of which slots reach which cell of the place, strongest first: in an
  interior it comes after the others in a cell its light does not get to (`fx::LightGetsTo`), and everywhere when the
  camera sees none of its light. The pixel takes only the first of them (below), so a lamp under the floor would push
  the one over it out. It stays in the cells of its shadow: a baked surface there gives back what its colours hold of
  the lamp.

A lamp counts only as far as its light can show (`fx::LampReach`, `fx::kLampNegligible`). The strongest lamp of a
pixel and the next ones up to `Settings::lamp_filtered` take their filter (a merged fixture and a moving light the
5x5, any other the 3x3; the still and the moving casters' faces alike), the rest one hardware-filtered tap; at most
`Settings::lamp_per_pixel` grid lamps light one pixel. A lamp fades in once its faces are drawn and out
before its slot goes to another. The last `Settings::lamp_moving` slots are for lights that move, which only add light
(no bake holds theirs): carried lanterns and torches, whose still faces are redrawn when they move, and the ships'
lanterns, whose faces are in their ship's space. A lamp without a slot lights nothing per pixel: no light without its
shadow. Interiors also get the room light (`fx::RoomLight`, a 3D texture of the baked colours around every point) as
the ambient of the lit models. A game that ships its interior light (Caribbean Legend: `<folder>_interior_lighting.json`
and `.irradiance` beside the models, `fx::InteriorLight`, `effects/interior_light.hpp`) has its materials drawn through
the interior families (`pbr_interior`, `pbr_layer_interior`; its lit draws `lit_interior`) wherever the place is an
interior, whatever the options:
inside the volume's box the ambient is recoloured (its luminance times the tint, `tint_mix`, and itself, all times
`diffuse`, faded in over `blend_distance`) and the light baked into its probes for the periods of the hour is added
(`shaders/include/ff_interior.sh`: every volume's grid of probes at unit 8, one above the other in one RGBA16F 3D
texture, each as eight slabs: the dc with the probe's validity, the first band and the distances to the nearest
surfaces in 16 octahedral bins; then a slab for every four windows with how much of each the room hides from the
probe). A volume's settings are the mix of the periods' own (`fx::InteriorSettings`; one with `static_lighting` keeps
the day's), and periods baked at different spacings are put on the densest one's lattice when the place loads
(`fx::InteriorGrid`). The texture is made once and written again when the hour's mix moves. A pixel takes the eight probes around it
as the game does, each weighted by standing in front of the surface and by seeing it through its bins, so the light
baked on the far side of a wall does not leak in; the eight are read for the surface's normal and the reflected ray
in one pass); the camera's
exposure takes the volume's `exposure_ev` where the camera stands in it. The place's windows (its locators of the
group `good_rays`, four corners each) add the daylight: per pixel the cosine-weighted share of its hemisphere a window
takes up (`fx::WindowFormFactor`, `ffInteriorWindow`) times the file's `window_lighting` intensity of the hour, in the
colour of the sky on a wall looking out times the volume's window tint, out to the file's reach from the window, less
what the probes around the pixel do not see of it (an HSEGI002 file; an older one has no such data, and its windows
light through the walls); of more windows than `Settings::interior_windows` (8, 4, 2 by preset) those whose light begins nearest to the camera. Not ported: the
probes' smoothing. A place whose preset has no ambient light (`environment::State::ambient_light`) gives its materials
none: its probes, windows and lamps are its light. Positions are absolute world. The textures are always bound (1x1 open ones when there
is nothing), since GL refuses a draw that leaves a shadow or 3D sampler on a unit of another type.

### Sun shadows (`shadows.hpp`)

Layers on one light basis around the camera's focus, all drawn in pre-game views so receivers of the same frame read
them. Each layer projects along its own direction onto the basis (a slanted orthographic projection), so receivers
compute one coordinate and slant it per layer (`fx_sun_map.sh`). The static layer holds the place's still geometry in
tiles with the holes its textures' alpha cuts; the dynamic layer holds the moving casters in every frame that has any;
it is published as a shadow volume and the place's own draws are left out of it.

The sun moves continuously (Caribbean Legend's hour, 350 s on land); the still geometry is drawn again when the sun is
`fx::kSunStepDegrees` (0.05°) from the newest drawing. While it moves the static layer has two slots: the older and
the newest drawing, and receivers blend them by the sun's way past the newest, so the shadows glide, one step behind
the sun, and at most one slot is drawn a frame. The moving casters' layer projects along the blend too, so their
shadows agree with the still ones'. The second slot exists only from the first step of a place on (time flowing over
still geometry; never at sea, where nothing still casts and the layers follow the sun every frame, nor where the
game moves the sun by its own steps, which redraw at once). A jump of the sun (a skip of time, a game's own step), a
region that leaves its guard band and a slant past `fx::kSunTurnDegrees` (the basis turns) draw slot 0 alone, along
what is shown at that moment. A cut-out texture, the geometry, the quality or the device changing void both.
`Settings::sun_every_frame` (`fx_sun_every_frame`, the game options' `sun_shadows_every_frame`) draws the still layers
in every frame along the sun instead, with no blend; no preset turns it on. Lit draws and the towns' relit walls read
the still and the dynamic layers; surfaces that hold their own static light read only the dynamic one, and only where
a moving caster's shadow can reach (`shaded()`). The map is an array at stage 15. A sun at or below the horizon gives
no shadows; indoors no sun map is made. The layers cover the shadowed region (`fx::kSunShadowRadius` around the
focus). While a place's trees cast and ask for their shadows farther (`render::SetEffectsFoliageCasters`' distance:
Caribbean Legend's `foliage.json` `shadow_distance`, 100 m) the array has a far layer per still slot: the same still
tiles over that distance, drawn with their slot (and only then), read with the still layer's filter (below) where the
region ends, so the jungle beyond it stays under its canopy's shade. The static layer keeps its fine texels near the
player (one wide static layer softened the leaves' flecks there). Layers: still slot 0, dynamic, far 0, then still
slot 1 and far 1 while there are two; a D16 layer is 8 MB at Высокая's 2048 and 2 MB at Средняя's 1024.

The clouds shade the sunlit places outdoors (`Settings::cloud_shadows`, `fx_cloud_shadows`, from Средняя up;
`fx::CloudShadeUniform`, `fx_cloud_shade.sh`): drifting patches of a value noise in the plane the sun's rays cross,
worked out per pixel with no texture and no pass, which dim the sun's share of the light in the lit draws and on the
sea's glare, water and foam. Their cover, drift and travelled way come from the environment state
(`cloud_shade_cover`, `cloud_shade_drift`, `cloud_shade_shift`). Surfaces that hold their own static light are dimmed
by part of it (`FX_BAKED_SUN`), as the game painted sun and sky into one colour. A clear sky, an overcast one (the sun
is gone already), a low sun, the moon and interiors have none.

The moving casters' layer is read with a 3x3 texel tent. The still layers (static and far) take the same tent at
Средняя (one tap showed the 1024 map's texels as steps along every edge) and where the game's data gives a sun
penumbra (`shadows.json`, `render::SetEffectsSunPenumbra`); at Высокая without the data, a wider four-tap filter. The penumbra that data asks for
(at most 3.1 cm in Caribbean Legend 2.0) stays below one texel at our map sizes, so no variable penumbra is drawn: a
wider one is reported once and drawn as the tent. The file's other keys (map size, update interval in frames, temporal
sampling) are not read: the preset sets the map size, the still layers are redrawn by the sun's step, and there is
no temporal resolve to take a rotating pattern.

### Shadow casters (`shadow_casters.hpp`, `include/storm/render/shadow_casters.hpp`)

What casts is decided by the lights, not by the camera. The lights publish the frame's shadow volumes (the sun's two
layers, the faces of the lamps that hold a slot): where a caster must be to reach the light's map, and how it is drawn
into it. The shim's caster entry (`Device::draw_caster`) offers every candidate draw into the game picture, drawn by
the camera or rejected by it (`render::ShadowCasterOnly`), and `submit()` puts it into each volume it meets, once. No
light keeps a caster list of its own.

- Static and dynamic: a volume names the owner whose still geometry its light keeps in a static layer. The static
  layer takes only that owner's still draws, the dynamic layer the lit draws but those, so the two never hold the same
  triangle.
- Kept draws: still models that are in no report (`ShadowCasterStill` of `render::kShadowStillModels`; the location
  marks them, `Location::MarkStillModels`, and says when one comes, goes or moves: `ShadowCasterStillChanged`) cast
  with their own draws, whose material says how. A light may keep them: its static volume, published in the one frame
  that draws its static layer, takes each and notes it (`ShadowVolume::kept`), and its dynamic volume leaves out what
  is noted. A draw not noted (its texture was late, its level of detail is new) is in the dynamic layer meanwhile, and
  the light counts it (`ShadowVolumeStats::to_keep`) and draws the static layer again.
- Spaces: a volume is in the absolute world minus its `origin`. The sun uses the device's camera-relative world, so its
  casters keep the game's world matrix; the lamps are absolute.
- With the light given, a caster is taken only when its shadow can cross the camera's view.
- The game's traversal adds what the shim cannot see: geometry the camera culls is offered through
  `ShadowCasterReach*` and drawn inside a `ShadowCasterOnly` scope (same draws, shadow volumes only); skinned nodes give
  their sphere in the current pose (`ShadowCasterBounds`; the model's `UpdatePoseBounds`); still geometry is marked (`ShadowCasterStill`). With no shadow volume in the
  frame the queries answer false and cost nothing.

### Casters (`casters.hpp`)

One rule for every pass that renders depth instead of colour (the sun layers, the lamp atlases, the AO bake): what the
colour pass's alpha test discards is cut out of the caster too (the product of the texture alphas the material's alpha
chain multiplies, against the draw's alpha reference; vertex, material and texture-factor alpha are not part of the
cut, so a fading character casts until it is gone); a blended material that does not write depth (glass, water,
particles) casts nothing; a blended material that writes depth (sails) casts like any surface. The caster programs
(`vs_ff_caster*`, `fs_ff_caster*`, `fs_ff_lamp_caster*`) live there too; none writes its depth, so early depth testing
stays on.

### Scene mirror (`scene_mirror.hpp`, `Device::scene_copies`)

The sea's mirror of the whole scene (`fx::SeaReflections::Full`; the sea's README, "Reflection"). The sea asks for it
each frame it is drawn (`render::SceneMirror`, with the still level); from the first draw of the picture after that,
in this frame and the next, the mirror has a target of half the scene's size and a view of its own (a side view, so
the scene's pass is not cut), and the camera mirrored in the water from the scene's view of that frame.

- What goes in: the picture's fixed-function triangle draws before the scene's boundary whose lowest point (the model
  node's sphere, else the draw's vertices) lies at most `SceneMirror::kReach` (25 m) above the water, without a user
  clip plane or stencil, sampling no target (a target drawn later in the frame than the mirror's view runs would be
  read stale).
  Shader ports stay out: their matrices are the game's own constants. The sky is not drawn: the mirror is cleared to
  0 and the sea takes the reflection cube where a texel stayed so (not where its alpha is low: the alpha the game's
  draws write is a texture's or material's, not a coverage). The reach: in the Tortuga harbours of both games and on
  the open sea by two ships, the draws whose lowest point is more than 25 m above the water were 0-4 a frame (<= 2 %),
  those 10-25 m up 13-20 % (rigging, the town on the hill), which a closer reach would leave unreflected.
- How: right after the colour draw's submit its bindings are kept and the same program is submitted into the mirror's
  view with only the projection changed: from the draw's view space through the mirrored camera, whose projection has
  its near plane on the water (oblique: nothing under the water is drawn). Its uniforms are the colour draw's (a copy
  carries the uniforms sent since the last submit that dropped them, and the shim sends all of its own for a draw that
  is copied); its light and the frame's shadow maps are the picture's. The draws' order is kept (a sequential view):
  blended draws such as sails and flags are drawn over what is behind them as in the picture.
- Cost: the copied draws a second time at a quarter of the pixels; `mirror_draws` and `mirror_skinned` in the frame
  work line count them.

### Under the sea (`sea_underlay.hpp`, `Device::scene_copies`)

What the water look mixes with the water's own colour (`fx_sea_scene_colour`): the scene behind the sea. Read from the
scene's own target it would cut the scene's render pass at the first sea draw, and a tile GPU would store and load
every sample of it once more. So it is drawn ahead of the scene, in a side view of the scene's size without
multisampling, from the scene's draws copied as the mirror's are (`SceneCopy`), and the scene stays one pass on every
GPU and backend.

- What is cut off: the sea gives each frame a lid (`EffectsSeaFrame::lid`), a plane no water in view rises above. The
  copies' near plane lies on it, so what stands over the water is not in the way of what lies under it: a hull, a pier,
  a shore are seen from the waterline down. Only draws whose vertices' box (a skinned one's node) reaches under the lid
  and the crests are copied; of the picture's draws the same are left out as from the mirror.
- What is behind it: the small sky of the sun shafts (`PostChain::PrepareSmallSky`), drawn for the sea too, else the
  colour the scene was cleared to.
- What is hidden: where the nearest surface before the sea (the sea's backdrop) is over the lid, or over the highest
  crest in view (`EffectsSeaFrame::crest`, the eye over it too), neither water nor anything under it is seen.
  `SeaDepth::Cover` lays the near plane there first, so a deck over a hull or a street over the town's ground costs no
  shading.
- Without a lid (the camera among the waves), when the camera turned or moved away from where it was laid (a cut), or
  with no view left, the scene's colour is copied from its target as it is at the first sea draw (`fx sea scene`): that
  frame's scene is cut in two.
- It is finished at the first sea draw into the scene, as the copy is taken there: what is drawn later lies over the
  water.
- Cost: `underlay_draws` in the frame work line; the "scene under the sea off" row of the bench.

### Town light (`town_light.hpp`, `fx/town_light.hpp`, `fx/sun_relight.hpp`)

On Средняя and Высокая the hour's sun relights the towns' lightmaps as a light ratio map per lightmap, which the
lightmapped draws multiply the game's own lightmap by (`ff_stages.sh ffTownRatio`, one more texture fetch): the
paint, its painted shadows and grain stay the game's at full resolution. Once per lightmap set the game shows (it swaps
sets by the hour) the direction the set was baked with is fitted (`fx::FitBakedSun`), then the set's tone
(`fx::CalibrateTownLight`) and the walls' (`fx::CalibrateTownWalls`), read from the place's cache file or made on the
bake thread. A set whose sun the fit cannot tell is not relit (dividing by a wrong sun's light would double the
shadows); nothing is fitted at night. The place's still geometry is drawn into the place's sun map along the bake's
direction once and again whenever the hour's sun moves by a quarter degree; each ratio map is then composed again
on the GPU, one a frame. The ratio's texels are about 0.2 m apart (`fx::SunRelight::RatioSize`), under 1 MB for a
town. The ratio fades in over `shim::kTextureFadeMs` and out when the town light is switched off; until it is there,
and on Низкая, the game's lightmaps are drawn as they are.

### Relief maps (`normal_maps.hpp`, `relief_generator.hpp`)

Each loaded texture reports its name and game file (`SetEffectsTextureSource`); `fx::ReliefClassifier` decides from
the path (and, for "bump" names, the pixels) whether it gets relief. Colour textures of the relief classes get their
maps made by PBRify's models in the game process the first time a draw that reads the map draws them; grey height
("bump") textures get none. Gloss maps follow the same path for gloss classes whose relief class has no height. Maps
are EAC RG11 with mips, read on a texture worker and uploaded when a draw first needs them (a smaller preset drops top
mips); with the parallax, cavity or gloss on, the material texture (R height, G gloss) is uploaded beside them. The
relief fades in over `kReliefFade`. A new scene, or settings that change which draws read the maps, forget which
textures were drawn and drop the generator's queue; one line per scene says what was looked up.

None of this, nor the neural ×2 textures, exists for a game that ships its own texture maps (`render::EffectsGame`, from
core's game profile): its «Обработка текстур» options are left off, and the renderer reports `texture_processing:
false` in the interface's "renderCaps" channel so that the settings screen does not offer them.

The generator (`ReliefGenerator`) runs one worker thread at nice 10. Only a texture the current scene draws with a draw
that reads its map is requested; requests are reselected by recent player distance before each job, alternating with
×2 upscales. The device follows the game: the CPU while the player sees the scene, the GPU only while no scene is drawn
or in a place's loading window (a GPU job stops at its next submission when the scene shows; the GPU networks are loaded
one by one only then too). CPU work takes `fx::CpuAdmission`'s share, asked again for every tile: all cores behind a
loading picture, in play a quarter of them (at most two, one when the device warms), so a texture begun behind the
picture goes on with the gameplay share once it lifts. The renderer's explicit hold and a device about to throttle pause the work. The models are loaded at the
first job and released after 10 s idle. A map is made once per game, method and map size.

### Neural ×2 textures (`upscale.hpp`)

Every texture `fx::ClassifyUpscale` gives a target gets an entry; its ×2 costs four times its memory, so only textures
drawn near the camera are resident at ×2. Each draw reports its distance; twice a second `fx::PlanUpscaleResidency`
picks, nearest first, those within `fx::kUpscaleNear` (a resident one until `fx::kUpscaleFar`) while they fit the
budget (`fx::UpscaleBudgetBytes` of the device's RAM). A chosen ×2 is read from the upscale directory on a texture
worker, or requested from the relief generator. Draws bind the ×2 in place of the texture; nothing else changes.

### Scene reveal (`scene_reveal.hpp`)

A location, the sea, the world map and the title load behind the loading picture in the stock loading transaction
(core `PrepareLoadingScene`); before each of its frames `render::HoldSceneReveal` asks whether the picture may lift.
`SceneReveal` holds one load: `Preparing` while a scene texture has no GPU copy, a first shadow pass is due, a
settings switch, the scene's Vulkan pipelines or its layered materials' texture arrays are in progress, or fewer than three full frames followed;
`Failed` while a mandatory resource failed (a location then stays behind the picture, with Cancel); `Ready` reveals.
Under a presented opaque cover a frame with something pending draws its scene for its resources only (the draws are
discarded); a full frame is drawn into the target it began with and presented. Once the mandatory part is ready the
quality products in progress (relief and gloss maps, ×2, the place's probes, the town light) hold it at most
`kSceneProductBudgetMs`; the rest fades in after the reveal. The title holds at most `kTitleRevealBudgetMs` from its
first loading frame and then `Expired` reveals it with what it has. A texture upload without progress for
`kTextureStallMs` stops holding (an ERROR names it); a load without any change for `kSlowMs` is an ERROR naming what
is pending. Time while the transaction is suspended (the app in the background) counts towards none of these.
`scene_reveal.cpp` samples the producers and forwards the shim's frame events.

## Diagnostics

A player who reports nothing pays for nothing measurable. Always on: the summaries every 30 s (`log.hpp`
`kSummaryPeriod`): `frame pacing:`, `frame work:`, `memory:`, `gpu passes:` with the frame's GPU time and
`effects: thermal status`, and, when it changed, the state of the background texture work (`effects relief:`,
`effects gloss:`, `effects upscale:`, `texture fades:`, `texture realize (play):`); a `slow frame:` line for a frame of
at least 80 ms and 1.7 times those before it, outside a load, at most one a second: its phases with the waits, its
slowest entity or service, the loads and sound starts inside it, its slowest script event and the pipelines the render
thread made meanwhile (`platform/frame_work.hpp`); while a place loads and for 30 s after it, every 5 s,
`load memory:` (the largest sum of the process's anonymous and swapped pages and the GPU's textures, targets and
buffers so far, what it was made of, and the least memory the system had left: the last such line before the system
ended the game says why); events (a location's readiness, a
load, a setting), errors and the stall watchdog; once a session, when the scene after the title is shown, `memory at
start` (anonymous and file pages at each phase of the start and the peaks up to it: where a start's peak happened).

Detailed diagnostics (`log.hpp` `DetailedDiagnostics`) are the About screen's «Подробная диагностика», off by default,
read at the start and at each return to the foreground (`renderer.cpp`; engine.ini `diagnostics_detailed` off
Android); `diagnostics: detailed on|off` logs each change. They add the per-pass GPU and render-thread times of
`gpu passes:` (sampled frames); the `render passes:` line (Vulkan); the parallax census (`effects parallax:` per frame and per texture, its coverage table)
and its work on every textured draw; and a texture's own lines (its relief map or request, a grey bump texture, a map
without height, its ×2 request, a character's skin colour), whose counts per scene the always-on
`effects: relief generation in` and `effects upscale:` lines keep; and a model's far LOD line, whose sums the always-on
`far LOD: N models` line keeps once the place's LODs are all installed.

## Shim (`src/shim`)

### Frame pacing (`frame_pacing.hpp`)

Android Frame Pacing (Swappy) presents each frame at a vsync on either backend: Swappy GL in place of
`eglSwapBuffers` (`patches/bgfx-swap-present-hook.patch`), Swappy Vk in place of `vkQueuePresentKHR`
(`patches/bgfx-vk-present-hook.patch`). The rate is exactly the «Частота кадров» setting at a whole number of display
refreshes (`swap_interval.hpp`); Swappy's auto swap interval and auto pipeline are off, so late frames or heat never
make it pace slower, and a frame that misses its slot is presented at the next refresh. About a second after a choice
the display's refresh rate is compared with the chosen mode and a new choice is made if the display stayed in another
mode (logged as an error). The ADPF hint session targets the swap interval with the game thread's CPU time per frame;
Swappy's CPU affinity is off. Without Swappy an error says why and the present is unpaced at the display's rate. Every
30 s a `frame pacing:` line logs the frame intervals (percentiles, a histogram in refreshes) and the mean present wait. The renderer
bench of a debuggable build (renderer/README.md, "Bench") is the one exception: while it runs, Swappy is set to the
display's fastest mode and the presents bypass it (logged), and each frame's GPU time is kept for it.

### GPU passes (`gpu_passes.hpp`)

Every 30 s, after `frame work:`, a `gpu passes:` line gives the frame's GPU time (bgfx's frame query, every frame,
each result once) as its mean and maximum, on any backend with timer queries (none: no line). With detailed
diagnostics it also says which pass of the frame takes the GPU's and the render thread's time: per pass (a view name;
views of one name added up) the GPU time and the render thread's submit time are a mean and maximum over sampled
frames, a pass absent from one counting 0 there. bgfx's per-view queries end the render pass at every view, which on a
tile GPU stores and reloads the targets (up to 2.4 ms more on an Adreno 830 frame), so they run in one presented frame
of 30 (`kSampleFrames`) and only with detailed diagnostics, and the line gives those frames' own GPU time beside all
frames' (the difference is the sampling's cost). A view's GPU time is the span between two bottom-of-pipe timestamps
around its commands: the GPU's work on it after everything before it finished, including what it waits for inside the
frame.

With detailed diagnostics on Vulkan a `render passes:` line follows every 30 s (`PassTraffic`,
`patches/bgfx-vulkan-traffic-counters.patch`): per frame the render passes, those of the scene and the views they run
through, and the megabytes (10^6 bytes) their load ops read, their store ops write and their resolves write, colour and
depth apart; per pass name (the view that began it; bgfx's depth resolve and resolve copies by their size) the same
with its draws (opaque / alpha-tested / blended / depth only); and every cut of the scene's pass with its cause
(another target, another rect, a blit, the profiler) and the pass that came next. With `STORM_VK_PIPELINE_STATISTICS=1` in the
environment at start (host measurements; not on the phones) each pass name also gets its fragment shader invocations
per pixel of its render area, by the same classes. `tests/renderer_bgfx/scene_passes_check.cpp` keeps a game
frame at a render scale in one scene pass with the traffic worked out by hand.

### Texture realize budget (`realize_budget.hpp`)

A texture's first draw makes its GPU copy on the game thread (cache key, file read, `bgfx::createTexture`), up to tens
of milliseconds on a phone. Behind a loading screen a frame goes by bytes: it uploads no more than `kPreparingBytes`,
and the scene is revealed when the last texture has its copy. In play the 3D scene draws make textures only
while the frame has spent less than `kFrameMs` on them, and always at least one: a draw past the budget whose texture
has no copy yet is left out of the frame (the frame counts as incomplete), and a finished transcode past the budget is
swapped in later. Everything is counted (`tex_realizes`, `tex_realize_ms`, `tex_realize_waits`) and logged every 30 s
(`kSummaryPeriod`) while it happens (`texture realize (play): ...`).

### A place's texture memory (`texture/core/place_budget.hpp`)

A place of a newer game has over two gigabytes of textures, and a phone's GPU shares its memory with everything else.
Three bounds hold a load:

- **Texels are not kept.** A texture made from a file remembers where its levels are in it (`SetTextureSource`). Past
  128 MB of levels in memory the oldest loaded textures drop theirs, and the first upload or the transcode reads them
  again. A transcode in the queue holds no texels, and 64 MB of finished ones wait in memory, the rest in the cache
  files. A texture without a file (a cube map, one made of memory) keeps its levels until it is uploaded.
- **Uploads go in portions** (the realize budget, above).
- **What stays on the GPU fits a budget**: an eighth of the device's memory. While a place loads its textures are summed
  up; if they are over it, the largest go without their top levels, one level at a time and of two equal ones a
  material's map before a colour, until the sum fits (nothing under 256 texels a side is cut). A place that fits is drawn whole. `place
  textures:` in the log says what the place weighs, what was cut and to what.

`engine.ini device_memory_mb` (developer key) takes the budgets of a device with that much memory.

### Texture fades (`texture_fade.hpp`)

A texture swapped in front of the player (a finished transcode for its interim copy, the neural ×2 and back) fades over
`kTextureFadeMs` instead of popping. Each store remembers the handle its draws bound last; when it changes while the
store was on screen a moment before, the previous handle is bound beside the new one and the fixed-function fragment
shader mixes the two by the stage's share: no extra pass, one more fetch while it fades. The previous handle goes to a
unit the draw leaves free; a draw with none free, a shader port and cube or volume stages swap at once (counted). A
replaced handle is retired, not destroyed, until no fade can read it (`kTextureRetireMs`).

### View schedule (`view_schedule.hpp`)

The shim opens a view whenever the game changes its render target. A pass into another target in the middle of the
scene (the sea's cube faces, the hulls' wakes, the sea's depth capture) would cut the scene's pass in two, and on
a tile GPU every cut stores and reloads the multisampled scene. `ViewSchedule` records what every view writes and
reads and its lane (Target, Scene, Post, Picture) and orders the views by lane where no dependency forbids it
(`bgfx::setViewOrder`; only the execution order changes). A view of another lane that still runs between two scene
views cuts the scene and is logged once per pair.

A frame has `kGameViewEnd - kGameViewBegin - 1` views. A pass that finds none left draws into the last view id, a 1x1
target nobody reads (`Device::sink_view`): it is left out of the picture, never drawn into another pass's target. The
frame's count of such passes is logged at its end whenever it is larger than any reported before.

### Depth pre-pass (`fx_depth_prepass`)

With `Settings::depth_prepass` (on «Средняя» and «Высокая»; the bench's «pre-pass 0» and «pre-pass 1» rows measure it) the opaque 3D draws
of the scene lay their depth before any colour is drawn, so the lit shader runs once a pixel instead of once for every
layer the camera looks through. `Device::submit_draw` submits the colour draw, then from its bindings a copy into the
view's twin: a view on the same frame buffer that runs right before it (`ViewSchedule::twin`), opened at the view's
first copy, and that takes the view's clear. The copy has the colour draw's vertex shader and a fragment shader that
writes nothing (`fs_ff_depth*`, one per vertex output set), its state without the colour writes; the colour draw keeps
its own (less-or-equal, depth write) and passes only where its depth is the nearest one.

An instanced draw of a game's material cut by its alpha (the foliage and its far pictures, several layers deep over a
wooded shore) gets a copy too, with `fs_ff_depth_cut`: the material's alpha alone, to the same coverage or test. A
program that can discard tests its depth after it has run wherever it writes depth, so the colour draw leaves the depth
to its copy (`DrawStateBits::cut`) and only tests it: the whole material then runs for the nearest leaf alone.

- Copied: perspective draws into the scene before its boundary, with an opaque twin (nothing discards: no alpha test
  that can fail, no clip plane) or cut as above, no blending, all colour channels, depth test less-or-equal with depth
  write, no stencil, no depth or slope bias, no vertex shader port, a vertex shader with a depth-only partner (not the
  skinned ones), triangles. Every other draw draws as without the pre-pass against a depth that already holds the nearest
  copied surface. That gives the same picture when nearer-or-equal wins and the draw either replaces the colour or
  writes no depth. A draw with a stencil or another depth test would see the later depth: the draws after it go to a
  new pair of views. A draw that writes depth without replacing the colour (blended, channels masked; source-alpha
  blending with an alpha of 1 everywhere replaces it) shows what was drawn before it, which copies of later draws
  behind it would already have hidden: the first draw after it that has a copy starts a new pair, so no copy of a
  later draw joins its pair. A run of such draws shares one pair: the game's skies, sun, sails, flags, ropes and grass
  are such draws, and a fleet's rigging costs a pair, not a pair per sail (one each ran a roadstead out of views).
- Equal depth: the two programs share their vertex shader, whose position is decorated Invariant
  (`patches/bgfx-shaderc-invariant-position.patch`).
- Uniforms: the copy carries only the transform and `u_ffProj` / `u_ffVs`, all its position reads, sent by the twin's
  own draws, a cut one also what its alpha comes from (the instances, the texture coordinates, the material's alpha);
  the colour draw's uniforms stay with it, so the twin never changes a value the view's draws rely on.
- Vulkan: a copy carries `STORM_STATE_PIPELINE_PAIRED` and is left out while the pipeline of its colour draw is being
  created (`patches/bgfx-vulkan-pipeline-cache.patch`): a copy alone would lay depth where no colour follows. A cut
  draw's own copy waits for no pipeline: its colour draw alone would lay no depth.
- Cost: the opaque geometry is drawn twice (vertex work, a second submission per draw) for the fragments it saves.
  The `render passes:` line counts the copies as depth-only draws.

### Vulkan pipeline sets (`pipeline_sets.hpp`)

bgfx reports every pipeline it creates with its recipe (`patches/bgfx-vulkan-pipeline-cache.patch`). Recipes are
recorded per scene in one file next to the device's pipeline cache, for one build of the engine (a recipe names its
render pass, which another build may never make: a file of another build is removed and the scenes record again);
when a scene begins its recipes are prewarmed on the pipeline threads while it loads, and the reveal waits (`HoldSceneReveal`: with the scene's other resources, or at
most `kRevealBound` for a scene the reveal does not know) until nothing is pending. Only 3D scene draws, Effekseer's
among them (`effekseer/system.cpp`, `renderer_interface`), may wait for a pipeline; interface, text, fader and pre-transformed draws take theirs at once. A scene draw left out for an
unpredicted pipeline is logged and learned for the next time; the first `kMeasureWindow` of play after a reveal is
measured and logged (a lost surface ends it: time in the background is no frame). A lost surface also starts the
reveal's wait again on return: a stay in the background is no wait for pipelines.
