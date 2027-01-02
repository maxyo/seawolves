# Graphics effects package for the bgfx renderer

Post-processing (tone curve, colour grades, bloom, sun shafts, lens flare, dither, SMAA, the
FSR 1 upscale and sharpening), sea improvements and per-pixel lighting for the fixed-function emulator (sun, point
and spot lights, sun shadows, every place's ambient-occlusion volume, relief from derived normal maps, aerial
perspective, wet surfaces). The package depends on bgfx and GLM (the engine's `storm_glm.h`, vector maths) and takes plain structs; `src/effects`
(`effects::Host`) owns the settings, feeds per-frame inputs and calls it. Licences: [THIRD_PARTY.md](THIRD_PARTY.md).

## Presets and options

The player chooses Low / Medium / High (`Settings::FromPreset`, `include/storm/fx/settings.hpp`). Every
preset renders the 3D scene at an internal height (900 / 1000 / 1000 lines, `fx_render_height`, never below half
the display) on taller displays and upscales it with FSR 1; interfaces are drawn at the display size. Low is
the legacy image with the upscale only; Medium and High add the effects listed in `Settings::FromPreset`.
What the phone makes from the game's textures is the player's apart from the preset (Texture processing,
`TextureProcessing`, `ApplyTextureProcessing`): the normal maps, the height maps (parallax, cavity; made with the
normal maps and drawn through them) and the neural ×2 upscale, engine.ini or app keys `texture_normal_maps`,
`texture_height_maps`, `texture_upscale` (a key left out is off); the preset decides only how an effect that is on
looks. Texture quality
(`TextureQuality`, `texture_quality`) is the resolution alone.
Where MSAA is unavailable `ConstrainSettings` replaces it with SMAA 1x (logged).

Single options are `fx_*` keys of engine.ini or `STORM_FX_OPTIONS` (parsed in `src/effects/effects.cpp`), for
development. Useful ones:

- `fx_gpu_profile=1`: the `effects profile:` line every 30 frames: GPU time of every frame, per view from the frames the `gpu passes:` line samples with detailed diagnostics (`../README.md`), and the effects' draw counts; off by default;
- `fx_wet_force`: forces a rain wetness for review;
- `fx_character_relief` (0/1/2), `fx_character_relief_strength`, `fx_character_parallax_depth`,
  `fx_character_skin_colour`: relief review (debuggable builds);
- `fx_light_linear`: linear-light sums (in no preset: the game's lights were tuned in gamma space);
- `fx_temporal`: the temporal anti-aliasing's inputs (below).

Parallax exclusions: the shipped list is `src/parallax_exclusions.inc` (`exclude <name>` / `include <name>` lines).
The log line `effects parallax: texture ...` (detailed diagnostics) says why a texture has no parallax.

## Build

Built with the renderer. Shaders are compiled offline with the pinned shaderc into embedded blobs for OpenGL ES
(`STORM_FX_SHADER_PROFILE`, default `300_es`) and Vulkan (SPIR-V); `shaders/shaders.cmake` lists every variant. Unit
checks of the CPU side (`storm_fx_core_check` and the `fx_*` ctests) are host checks (`tests/renderer_bgfx`, label `renderer`).

## Rules

- No silent fallbacks: `ConstrainSettings()` is the only place a request is lowered, before rendering, and every
  change comes back as a line of text. A call that still cannot be honoured is refused and reported once as an error
  of the renderer's log (`storm/render/log.hpp`).
- Stage 15 belongs to the shadow map, stage 14 to the derived normal map (and `SeaDepth::Texture()` in the sea
  shader), stage 7 to the gloss / relief material.
- Normal, height and gloss maps are made on the device from the player's own textures (src/libs/relief); never ship
  or commit them.

## Design notes

### Post chain (`post_chain.hpp`)

```
scene ─► [wobble] ─┬─────────────────────────────► composite ─► [SMAA] ─► [EASU] ─► [RCAS] ─► target
                   └► bright pass ► down… ► up… ──┘ (bloom,     edges,     (scene     (target
                                                     + shafts)  weights,    → target   size)
                                                                blend       size)
```

The composite's tone curve is AgX on the luminance, and the grade a 3D table of the display's values; a game whose
data gives its camera as `"type": "aces"` (Caribbean Legend's per period, `AcesCamera`) has an ACES chain instead,
baked into the table indexed by the log2 of the scene's light (2^-12..2^4): the camera's grade in the order its data
was made for (white balance, contrast in ACEScc around mid grey, colour filter, lift / gamma / gain and saturation in
AP1), then the ACES 1 reference rendering (the RRT's sweeteners as aces-dev has them, the tone scales as Stephen Hill's
fit, the SDR ODT's surround and desaturation), sRGB. A camera whose data is made for the luminance
(`AcesCamera::by_luminance`, found by the game's own camera shader: `scene_data::CameraGradesLuminance`) moves its
contrast there by at most contrast - 1 stops and takes the display's luminance from one rational curve; the colour keeps
its difference from grey in proportion, held back smoothly near the display's gamut. The same contrast in ACEScc would
crush the shadows and push the colours apart.

Everything before EASU runs at the scene's internal size; EASU runs when the scene is smaller than the target
(`Settings::render_height`), RCAS and the lens flare at the target size. With `Settings::PostIsIdentity()` the chain is
a single copy; passes that are off cost nothing. Everything runs in gamma-encoded RGBA8 targets.

### Temporal anti-aliasing (`temporal.hpp`, `velocity.hpp`)

`Settings::temporal` (key `fx_temporal`; the desktop's `anti_aliasing` option's value 4; in no preset yet) draws the scene jittered with its motion vectors
and upscales it with Arm ASR (the FSR 2 algorithm) in EASU's place; it replaces MSAA, alpha to coverage and SMAA
(`ConstrainSettings`). ASR needs compute shaders, images and four colour attachments, which bgfx's OpenGL ES 3.0
backend has not: it runs on Vulkan, and a device without them keeps its anti-aliasing, with a line in the log.

- **Jitter.** Every draw into the scene before its boundary is shaken by a sub-pixel offset in the clip fix-up that
  ends its vertex shader (`ClipFixup`, used by the shim's draws and `effects::BackendProjection`): the upscaler's
  Halton (2, 3) sequence, a cycle of 8 times the square of the upscale ratio (`JitterPhases`, `JitterPixels`).
  Pre-transformed draws, shadow maps, reflections and everything after the scene boundary are not shaken.
- **Motion vectors** (`Velocity`): an RG16F texture of the scene's size, each pixel's motion to where its surface
  was in the previous frame, in texture coordinates, without the jitter (`fx_motion.sh`). Two views after the scene
  write it: the camera's pass reprojects every pixel through the scene's depth with the camera of both frames (the
  game moves the camera's position into every world matrix, so its step is the device world's origin's,
  `Lighting::world_origin`), then copies of the draws whose world matrix moved (`render::PreviousWorld`, handed over by the model nodes and the
  ships' sails, ropes and shrouds through `render::MotionHistory`) draw their own motion over it. A copy has the
  colour draw's vertex shader and a velocity fragment shader per vertex output set (`fs_ff_velocity*`), and is
  depth-tested equal against the scene's depth, so it lands only where its surface is the nearest. One matrix per
  draw (`MotionMatrix`) takes the pixel's jittered clip position to the previous frame's clip position.
- **Not moved by their own motion yet** (they get the camera's): the bones of skinned characters (a character moves
  with its node), the wind's sway, flags, the grass and the sea (vertex ports), Effekseer effects, instanced trees;
  a draw without a previous frame (its first frame) is not told apart.
- Cost: one full-screen pass at the scene's size, a second submission of each moving draw, 4 bytes a pixel.
- **The upscaler** (`TemporalUpscale`, shaders `fs_fx_asr_*`, `cs_fx_asr_*` over `include/fx_asr.sh`): the library's
  passes at its "Quality" shader preset, on the composite's picture (after the tone curve and bloom, so they run at
  the scene's size): the luminance pyramid (compute), the dilated motion and the previous depth reconstructed (an image
  atomic), the depth clip, the thin features' locks (compute), the accumulation into a history at the display size.
  Its sharpening is ours: RCAS follows as after EASU. The picture is exposed already (exposure 1, no reactive mask);
  a cut (`Frame::scene_cut`) or a frame without the previous camera resets the history. Its shaders are the 32-bit
  path (highp), gathers as four texel fetches; the CPU side (constants, the jitter sequence's smoothing) follows the
  library's `ffxm_fsr2.cpp`. Its targets: 29 bytes a scene pixel and 40 a display pixel, 135 MB for a 1778 x 1000
  scene on a 1920 x 1080 display.

### Sky (`sky.hpp`, `sky_model.hpp`)

The visible sky of every game (`render::DrawSky`, from the weather's sky entity) is computed in one triangle at the far
plane behind what the scene has drawn, in the scene before its geometry and in the sea's reflection (`fs_fx_sky.sc`;
`sky_model.cpp` is its CPU side, function by function):

- **Atmosphere.** Single scattering over a planet of 6371 km: molecules up to 8228 m, haze up to 1800 m, an ozone
  shell from 30 to 38.2 km that only absorbs. The metres of each along the view and towards the light, the molecules'
  and the haze's (Henyey-Greenstein) lobes, the light passed on as e^-t averaged between the view's and the light's
  optical depths; times the environment's day radiance about the sun and the night's about the moon, blended by the
  daylight. The sun and the moon run through the day for every game: the
  sun's light path eases onto the horizon, its glare in the haze dims and reddens as it sets, and the low sky is
  graded into a clear twilight (`fxEveningSky`): the reddened light low on the sun's side, the molecules' blue
  overhead, a rose band of the two low on the far side, and an afterglow in the upper air to 12 degrees after sunset.
- **The authors' grade** of that air (`fxSkyLook`, `environment::SkyLook`), where a game's atmosphere data has one; the
  sky state and everything that takes it keep the ungraded air.
- **Stars** on cells of 1/2500 of a direction, 4 % of them lit, brightness to the 60th power, four samples per
  pixel, their mean where a pixel spans many cells; they fade in as the daylight goes.
- **Discs.** The game's sun and moon sprites (`render::SetSkyDiscs`, from the sun glow's `SunTexture` and
  `MoonTexture`) on quads facing the eye, of the environment's half sizes: the sun's in its own light, reddened near
  the horizon and turned with the camera's yaw; the moon's white at night, with a faint halo of its light.
- **Clouds** (below).
- **Haze band** at the horizon, in the sky's colour a little above it under the rain clouds' cover (or its own),
  computed on the CPU for eight azimuths and blended between them, and the **height fog** between the eye and the
  sky's distance in it.
- The sum times the exposure is compressed into the 8-bit picture as the material programs' light is
  (`fxSceneCompress`); the post chain's tone curve follows. Its alpha is the share of the sky behind the clouds left in
  the picture. The sky state keeps, under the rain clouds' cover, the horizon's colour
  on the display's scale (the aerial fog, fog that takes the sky's colour), the clear atmosphere's cosine-weighted
  mean above the horizon (the fill on the clouds), and the same with the cloud layers composed over it, each by its
  means measured once from its cube (`CloudMeans`): the light the sky gives an upward face, as the game's irradiance
  cube holds the full cloud layers (the fill of the scene multiplies it, `environment::ResolveSkyFill`; nothing comes
  from under the horizon, as in the game's cube).

**Clouds** are lit by the hour's terms of a game's cloud look (`fxCloudShade`, CPU side `CloudShade`): each texel
holds its response to light from the six axes (six-way lighting); the response towards the sun, raised to the
period's contrast, takes the sun's light, reddened and warmed while the hour is dawn or sunset, or the light through
the clouds near the sun where that is more (a smooth maximum); the sky's light is the fill tinted towards the atmosphere behind the cloud; at
twilight the side away from the sun takes a tinted, dim sky light and the low sun lights the clouds' bases; the moon
lights them by night; thin edges take a multiplier. The hour's look (`environment::CloudLook`) blends the periods.
A game whose layers are its own cloud files and that is lit by its hours (Caribbean Legend 2.0, `GameCloudTerms`) takes
its sky's newer terms: the fill weakened by the square root of the luminance of the atmosphere behind the cloud, dense
clouds keeping their own light near the sun and the moon, the rain layer fading in evenly, and the tops' tint (`fxCloudTopsTint`): the part of a cloud facing up (its upward response over both vertical ones)
warm on the side of a low sun and pale where a bright moon stands in view, the sheltered part cool; generated layers
keep the older ones. The scene's fill does not light a generated layer: the clear sky it stands in does, by the
cloud's ambient response times `SkyState::cloud_light` (the mean of the sky's light on a face looking up and on one
looking sideways, `u_fxSky[32]`), at every hour, so its bases follow the evening and night sky about them and are never
darker than that light allows.

Three layers of two cubes each draw them: the rain layer, shown by its cover (faded in, or revealed through three
octaves of value noise for the older terms) and opaque where full (it replaces the sky), the base layer over the upper one, both shown by the hour's opacity. The cubes are sRGB textures (the
responses sRGB-encoded, the alphas linear).
A game's layer turns about the vertical at its own speed; a generated layer drifts over its plane (`fxDrift`: the
direction moved by the drift over the layer's height, `kDriftHeight`), and once it has drifted 0.35 of that height
`Sky::FollowDrift` makes its cubes anew at the drift on two background threads and fades them in over 6 s over the
old ones (six more cube samplers, read only while fading). Each layer shows where its alpha passes a cut (`u_fxSky[11..12]`; a
game's layers show their alpha as it is). Generated layers add two octaves of value noise to the cut near it
(`fxCloudDetail`, `kGeneratedCloudDetail`): the edges keep a finer grain than the cube's texels.

- A game whose atmosphere lists baked cloud files (`render::SetSkyCloudFiles`, Caribbean Legend 2.0's `.bmsky` in
  `atmosphere.json` `textured_clouds.layers`: the first file of each layer) draws those (`cloud_file.cpp`). A file is
  a zip archive: a JSON manifest (format, model `scalar-six-way-v1`, the light and ambient scales) and BC5 cubes of
  1024² or 2048² faces with their mips, two channels each: the responses to light from +x and +y, +z and -x, -y and
  -z, and the coverage and the ambient response (the responses premultiplied by the coverage, linear; the maps hold
  their square roots, which the game's sky squares), and a horizon
  map of a cube per sun direction of the bake, which is not read. The level of at most 512² is decoded into the two
  RGBA8 cubes of the textured layers (12.6 MB a layer; 48 ms for a 1024² file, 170 ms for a 2048² one on a desktop
  CPU). A rain layer that lists no file is generated (below, the rain deck alone, 25 ms).
- For a game without them the sky makes a base, an upper and a rain layer at load (`GenerateClouds`,
  `cloud_cubes.cpp`; 0.8 s on all cores of a desktop CPU, 46 MB at its peak; 512², 256² and 128² RGBA8 faces,
  16.5 MB, and 1.3 MB of noise kept for the next load). The base and upper layers' pattern is drawn by a seed
  (`CloudLayers::seed`: WEATHER gives the game's date, so each day has its sky and a loaded save the same one; a new
  seed makes them again at the next load): the turn and shifts of the volumes and the planes. The base layer is
  Schneider's cumulus ("The Real-time Volumetric Cloudscapes of Horizon Zero Dawn", SIGGRAPH 2015) baked instead of
  marched per frame: a tileable Perlin-Worley shape (64³ over 6 km), turned and shifted by the seed and moved by a
  large warp (900 m over 11 km) so its tiles do not repeat, times a large untiled modulation that groups the clouds,
  times a height profile over 1500..3700 m (a sharp rise at the base, a fall towards the top), eroded by one Worley
  octave (32³ over 1.6 km). The volumes are box-filtered to the texel's footprint. A texel's alpha is the largest
  density along its view ray (the pixel is cloud at any cover where the cut is below it, so the cut keeps flat bases
  and rounded tops that rise the denser the shape; low clouds stand up from the horizon, seen from the side); the cut
  is the alpha the cover's share of the sky passes (`CoverCut::ForCover`). Its responses are Beer's law along the six
  axes (8 steps of 90 m) from where the eye meets the cloud of half the cover, the density above that cut being the
  extinction, worked out on the half-size cube and taken bilinearly. The upper layer is a thin altocumulus sheet at
  5500 m (cells of 1.4 km in groups of 20 km) covering `kUpperCoverShare` of the weather's cover, lit through its
  thickness; its cells are rounded (a cellular field broken by noise, a 250 m warp), not warped noise. Responses are scaled so their means are Caribbean Legend's cumulus cube's (rain deck: its rain cube's);
  sRGB-encoded, the alpha linear. The rain layer is an opaque deck whose base sinks where it is denser, the same for
  every seed.

A fog with a height layer of its own reaches the draws at the eye's density and the aerial fog lays it out with height
(`ComputeAerialFogHaze`).

### Light falloff (`light_falloff.hpp`)

Every light of the per-pixel lighting (lamps, torches, candles, lanterns, the game's D3D point lights) has one falloff.
The game describes a light by D3D9 attenuation constants tuned by eye in gamma space; in linear light most of them burn
white next to the flame and are gone a few metres away. Each is turned once into a windowed inverse square with a soft
core:

    linear light at distance d = colour² · intensity · window(d / radius) / (d² + core²),
    window(x) = (1 - x⁴)² for x < 1, else 0

`radius` is `reach` times the distance at which the game's light falls to `kGameLightFloor`; `intensity` makes the
light equal `level` times the game's at `kMatchShare` of that distance; `core` grows until the light next to the flame
is at most `level` times the game's there. Without `FX_LIGHT_LINEAR` the shaders take the square root, so a light looks
the same either way. `fxLightFalloff` (`fx_lighting.sh`) mirrors it.

A game whose lights.ini gives its types a profile of their own (Caribbean Legend: `coreRadius`, `falloffWidth`,
`brightnessScale`; `LightProfile`) keeps it as it is, its colours taken as linear light:

    linear light at distance d = colour · 100 · brightness / π · (edge / (1 + (max(d - core, 0) / width)²))²,
    edge = max(1 - d² / radius², 0)

(the game multiplies the brightness by 100, `kProfileBrightness`, and divides its diffuse term by π; ours does not). `LightShape::width` carries 1 / width to the shaders (0: the windowed
inverse square): in a lamp slot as minus its third component, in a point light as minus `params.y`, in an aggregate
group's second texel.

### Place probes and visibility (`place_probes.hpp`, `visibility.hpp`)

One set of rays per place gives everything its still geometry contributes that does not depend on the hour. From the
centre of every cell of one grid, rays run to the nearest thing the place draws (`fx::Occluders`, its textures' holes
cut): `kSkyRays` over the sky, cosine-weighted, for the visibility volume and the near sky the game's town lightmaps
were painted with (`TexelSky`); where occlusion is asked for (every place with the AO volume on) also `kProbeRays`
over the sphere, no longer than the occlusion's radius, for the ambient-occlusion lobes. The visibility is the same
with or without the lobes: the rain, the sun's reach and the sky light read it. Outdoors the grid covers the part one
is in, with the air over it: a town's lightmapped ground, where there is none the ground one walks on. What the place
draws may be a whole island, over which the same number of cells is some 13 m each. The lobes count an occluder within `ao_radius` (1.5 m) of the cell,
above and beside within `kAoRadiusCells` cells if that is more: a town's 1.4 m cells still see the arch over the
street and the wall across an alley, while the ground below counts as a room's floor does, so a figure on open
ground reads open. One rule for every place; a room's grid is finer because a room is small. The shader takes the
lobes as they are, wherever the sky is seen (`ff_fragment.sh`). The cache is one file per place named by the key of everything the rays depend
on (`PlaceKey`); its sections carry their own keys (the probes, the town light's sets).

The AO volume darkens only a surface that has no occlusion of its own (a game material's rma map, a stage-1 map, a
vertex's, a tree's): such a draw binds it off, and a place where no draw would take it (`Counts::ao_wanted`) bakes and
binds none; the host logs each place's counts. Such a map knows its own object alone; what things standing together take
from each other is the contact occlusion's, which every still surface outdoors takes.

The visibility volume says how open to the sky every point is: per cell the cosine-weighted share of the upper
hemisphere that reaches past the geometry (rays to the place's bounds, so a high hall reads closed), and the share of
directions more than 15° up that reach out (whether a sun can get there at all). A cell inside the geometry takes the
most closed of its open neighbours, so a wall does not carry the outside into the room. A room (a place with
walk points) no sky gets into has none in any cell: its walls are thinner than a cell, and the open sky behind them would
come through the filter as an unshadowed sun on its joints and edges (no sun map is made there). It is told by rays from
every surface seen from where one walks (`PlaceProbes::sealed`).

### Contact occlusion (`contact_occlusion.hpp`)

Under and between crates, at the foot of a wall and in the corner of a step little of any light gets in. A town's probes
stand too far apart to see it, and a material's own occlusion map was made of its object alone. Caribbean Legend has it
from a screen-space pass over every frame; the things are still, so here rays find it once, with that pass's numbers: an
occluder counts within 0.9 m, less with its distance, and what is left is the visible share to the power 1.5 (times
`fx_ao_gain`). As there, it multiplies the surface's own occlusion and darkens the direct light too.

The samples hold four lobes as the probes do and stand about 0.25 m apart, but only in bricks: the cells of the probes'
grid within 1.4 m of walked ground where rays from the surfaces find something occluded. Neighbouring bricks repeat the
samples on their shared side (traced once), so there is no seam between them, and next to a cell without one the
occlusion is under what can be seen. The bricks stand above the probes' two slabs in the same texture, each cell's brick
number in the two bytes its visibility leaves free: a pixel away from things costs one fetch, one near them a filtered
read more.

A surface reads one sample's step off itself, where its own plane takes part of the lobes; that part is known
(`ContactOcclusion::own`) and divided out, so an open floor, wall or slope keeps all its light. A town's lightmapped
ground takes it too: its lightmap has the shade of buildings, not of a crate's foot. Not for what moves (characters,
sails), foliage or rooms (their finer grid sees it). Grids with cells under three steps, a ship's deck, have none. A
place whose bricks pass 4 MB gets a wider step.

### Ray bakes (`bakes.hpp`)

The place's probes, the town light and the far LODs bake on threads of their own, apart from the texture workers, so a
long or paused bake never holds up a transcode; cache reads run first on a load thread, so a cached result never waits
behind a running bake. A bake is cancelled when its owner drops its ticket and by `ShutdownBakes` (a running one stops
at its next piece). Every piece takes a permit of the shared CPU admission (`cpu_admission.hpp`): behind a loading
picture all of them, in play at most two threads, kept off the fastest cores.

### Town light (`town_light.hpp`, `sun_relight.hpp`, `sun_fit.hpp`)

The game's lightmaps were baked by hand for a near-noon sun whatever the hour. Fitted on FortFrance and SentJons
ground, their luminance is about 0.04 + 0.14 sun + 0.26 sky (R² 0.46; sun alone 0.38), the rest texture-like paint.
The town light rasterizes each lightmap's texels (with a gutter for bilinear filtering), reads their sky from the
place's probes and the bake's sun by rays, fits how the lightmap was lit (`CalibrateTownLight`), and composes the
ratio for the hour's sun on the GPU.

`SunRelight` does that compose: no rays, no CPU compose and no copy of the game's lightmap. The place's sun map is one
D16 map of the still geometry along the sun. The bake's sun is read once per lightmap through the same map and filter,
so what the map cannot resolve (a railing thinner than its texel) is missed by both suns and its painted shadow stays.
Each compose pass writes, per ratio texel, (a + b sun + c sky) now over the same with the bake's sun, log-encoded: a
texel e (0..255) holds 3^((e - 127) / 127), 127 exactly 1, steps of 0.9 %, filtered in the log. The ratio map is far
coarser than the paint (about 0.2 m a texel, under 1 MB for a town). What does not depend on the hour (positions,
normals, sky) is packed once per lightmap into 10 bytes a texel on the CPU and uploaded only for a pass.

### Parallax trust (`parallax_trust.hpp`)

PBRify's height is right for plain wood and stone and wrong where the picture is a window, a door's glass or a sign:
the parallax shifts a pane against its frame. A per-texel mask made with the relief takes the parallax away only there
(normals stay everywhere). Two classical detectors on the colour and the height at the map's size, both on blobs
rather than thin joints: a recess (deeper than its surroundings and darker than its neighbourhood, compact enough to be
a window) and glass (dark and uniform over a blob). What they find is grown and feathered so the parallax fades out
over a few texels. The mask is part of the relief method (`kHeightMapVersion`) and stored in the material's height
(where the trust is t the height is 1 - t (1 - h)); the file also keeps the share of trusted texels, by which a texture
with almost none gets no parallax (`kParallaxMinCoverage`).

### Gloss maps (`gloss_map.hpp`)

The gloss is PBRify's roughness network's, run with the normal and height networks and corrected for this game
(`GlossOfRoughness`): the GGX perceptual roughness becomes a Blinn-Phong power 2^(3 + 4.5 g); texels below their
surroundings in the height keep a quarter of it; dark texels lose it except on metal (the model reads baked dirt as
smooth); metal texels by colour (`GlossMetalMask`) keep at least half and tint their highlight; matte classes are
capped. Which textures get a gloss map and which are metal is the path's class (`ClassifyGlossName`). The maps are
cached on the device, never shipped.

### Ship wakes (`sea_wakes.hpp`, `wake_trail.hpp`)

`Settings::sea_wakes` (Medium and High). What a hull leaves is churned water, drawn as foam. The sea's ship wake (its
settings' `fft_ship_wake`) is drawn instead whenever its target is (`effects/ship_wake.hpp`, the sea's README); these
are drawn where it cannot be.

- **The trail astern.** `WakeTrails` keeps where each stern has been: a point every `kSpacing` metres of its way,
  with the game time it was laid and how hard the hull churned the water there (`Strength`: nothing under
  `kSlowest`, drifting or going astern; whitest from `kFull`). Each frame the track becomes a ribbon, two vertices a
  point, as wide as the band has spread by its age. The pixel shader (`fs_fx_wake.sc`, `fx_wake_trail.sh`) turns age
  into foam (dense for the first seconds, then `kFoamLife` seconds to 1/e, gathering along the band's edges and
  breaking into patches) and into the calmed band that outlasts it (`kLife`). Everything is a function of where the
  water is and how old it is, so a hull that slows lays less, a hull at rest lays nothing, and what was laid fades
  where it lies; nothing follows the hull.
- **The bow wave.** A second ribbon around the waterline (the hull's stations) from ahead of the stem to astern of
  the stern, the water at each section as old as the distance from the stem over the hull's speed: white where the
  stem cuts the water, a streak along the hull, by the hull's speed and length (`BowStrength`).

No band begins or ends at an edge: each fades in and out over `kRamp` metres along its length and over metres across,
more than two texels of the target, so its front moves with the hull and not texel by texel. The waterline the bands
are drawn around is the ship's, which follows the solved one smoothly (`ship/src/waterline_follow.hpp`).

Both go into one RGBA8 target of `kSize` texels over `kExtent` metres around the camera (R foam, G calm), cleared and
redrawn every frame and blended as the maximum, so crossing wakes do not add up. It exists only once a hull makes a
wake in its reach. The Sea2 pixel shader reads it once (`sea_wakes.sh`): the calm fades the bump detail, the foam
becomes pale aerated water under a lace of the game's foam texture read at two scales (the second a whole multiple of
the first: `seaFoamFine`), lit by the sky above and by the weather's sun (its colour by its height, nothing while clouds hide it or at
night), times an albedo (`seaFoamLight`: dark at night, never brighter than an overcast sky). Towards the target's border the wake fades out by the distance
from the camera (`seaWakeReach`), so a trail enters and leaves unseen. The foam's patches come from a pattern fixed in the water (`fxWakeClump`,
periodic over `kPatternTile`). Ages run on the sea's game time: a pause holds them, time acceleration speeds them.
The trail of a hull that is no longer reported ends where it was last laid and ages out; a jump of more than `kJump`
metres starts a trail anew; after frames without the sea, trails of hulls that are not in the first frame are dropped
(another scene). The game's own foam ribbons (`ShipTracks`) are drawn over the sea as before.

### Lamp halos (`halos.hpp`, `surface_halos.hpp`)

A game's lamp objects with a glow in their material file (Caribbean Legend's `fonar`: size in world units, intensity,
colour, distance it is seen to, offset from the object's centre) get the soft corona of that game, of one of two shapes
(`halo_shape.hpp`), each a core and a wide lobe:

- a lamp without an emission map, and a light with a glow of its own: a point's, e^(-3 r^2) + 0.16 e^(-r^2 / 2), r in
  the glow's sizes, round the light. A lamp that names its place by an offset has it there, from the object's centre;
  any other at its model's lights (the locators of the light groups: its candles; `HaloPoints` makes those closer than
  a glow's size one), and the parts of one lamp share that glow. The centre of a candlestick is the middle of its stick,
  where that game leaves it. A model that names no light takes the place's lights within it (the candles its
  designers lit one by one: a church's wall candles are one object of eight), and its centre stays only for a lamp no
  wider than two sizes of its glow: over a wider one it would hang in the air;
- a lamp with one: what of its surface shines **and the camera sees**, blurred by a Gaussian of 0.35 sizes (0.85 of it)
  and one of a size (0.22), and none over the shining texels themselves, as that game does it (`SurfaceHalos`, below). A
  blur keeps the light it spreads, so such a glow grows with the shining surface: a torch's small flame glows little at
  an intensity that would light a whole crypt as a point's. Its brightness follows the emission's of the hour. The
  object's own scale scales its glow.

A glow is a colour of the picture as it is shown, not light of the scene: the frame's glows are collected while it
draws and laid over it by the post chain's composite, after the exposure, the camera and the tone curve, as that game
lays them: as a screen (what a glow over a lit wall adds shrinks as the wall nears white, so it keeps its hue) **in
linear light**, before the picture is encoded for the display. The space matters as much as the numbers: a candle's
0.12 of red is a warm 0.38 on the display; added to the encoded picture it would be a third of that, and a mixed
colour would lose its green and blue and turn red. The picture is encoded by the grading table, so the glows are drawn
into a target of their own first (half the scene's size, `PostChain::SubmitGlows`; screens among themselves, which
comes to the same as one after another over the picture), and the composite takes the table's result back to light for
the pixels that have a glow. A frame without glows costs nothing. A lobe narrower than 0.7 texels of that target is
drawn as wide with its light kept (`HaloAtLeast`), or a far lamp would flicker as it moves between texels.

A point's glow falls to nothing at its reach (`HaloReach`), inside its quad, and is drawn whole, without the depth test: a
flat quad at a lamp on a wall runs into the wall beside it, and the depth test would cut it there along a straight
line. It is drawn in the share the lamp is seen, as that game does it: the vertex shader reads the finished scene's
depth at 8 x 8 places over a square right before the lamp's body (64 texels a corner, 256 a lamp), so a lamp half
behind a wall glows by half, in the same frame. A body smaller than 4 pixels of the scene is looked for over 4 x 4, or a
far lamp would come and go at once (that game takes 2). The game's lens flares (`flare_*`) are not drawn, and its dimming
of a point's glow over the lamp's own body is not done.

**The glow of a shining surface** (`surface_halos.hpp`):

1. the lamp's draw is submitted a second time (`Device::submit_draw`, `Lighting::place_surface_halo`) into a tile of an
   atlas of 512 x 256: the part of the picture round what of the lamp shines (its box is measured once, when the model is
   loaded: `MeasureHaloSurface`) and 3.5 deviations of the glow more, on 16 to 64 texels a side, two a pixel of the scene
   while that fits. A texel holds the emission's light times the share of four places in it where the finished scene's
   depth does not hide the surface, so a hand or a ledge before embers takes away just those embers. Half a lamp seen
   gives half of the light, from its own place. The surface's depth is taken at the middle of the scene's pixel it is
   compared with; a pixel's width at that distance is no difference;
2. two passes over the tiles alone blur them, one an axis, both lobes at once: at most 33 bilinear readings a texel;
3. a quad a lamp lays its tile over its place in the glows' target.

That game draws the lamps into a mask of the whole picture (RGBA16F) and copies each one's part of it into a tile of 64 x
64 before the same blur; drawing into the tiles needs neither. The atlas holds 32 tiles of the largest size; a lamp that
finds no room has no glow that frame, and the log says so once. Both kinds of glow need the scene's depth as a texture
(`RendererState::scene_depth_read`); without it there are none, logged once.

On «Средняя» and «Высокая» (`fx_lamp_halos`), with the post chain and its grading table.

### Window rays (`window_rays.hpp`, `interior_light.hpp` `MakeWindowRay`)

The daylight in the air before a room's windows, where the game's data says where they are (`InteriorLight::windows`;
Caribbean Legend). A beam is the window's parallelogram drawn out 4.5 m along the light: along the sun's rays where it
stands before the window, elsewhere the sky's, weaker and falling gently into the room; none by night. Each beam draws
its box's outline once into the lamp glows' half-size target and gathers the light between the eye and what is seen in
six steps (`fs_fx_window_ray`, the same form as `WindowRayAt`), so a pillar or a person before it hides it. Needs the
scene's depth as the glows do.

On «Средняя» and «Высокая» (`fx_window_rays`).

### Sun shafts (`post_chain.hpp` `Frame::Shafts`)

One technique for every game: the rays of the sun or the moon through the gaps in palms and rigging.

- **The sky as drawn.** The sky is drawn a second time, into a target of the shafts' size (`PostChain::
  PrepareSmallSky`, a view ahead of the scene's: the scene's pass is not cut for it), in the frames whose light is on
  the screen. Its colour is the reference for what is still open sky later. Its alpha (`fs_fx_sky`: the share of the
  sky behind the clouds left in the picture, 1 clear, 0 under a solid cloud) is not used.
- **The source** (`fs_fx_shaft_mask`, the scene's size over `sun_shaft_divisor`): the light's own, not how bright a
  game draws its disc and halo. Its shape is e^(-2 r^2) fading out by r^2 = 4 (r the angle to the light over the
  source's radius), only above the world's horizon; a cloud over the light does not weaken it. Its strength is the
  light's luminance in the scene's units (the disc's light times the exposure, effects.cpp `Host::shafts`), the whole source at the picture's white or above: the sun by day gives all of
  it in every game, a dim moon next to nothing. Times the open share of the sky: every world draw comes after the sky,
  so a texel is open where the world is as bright as that sky there (a sixth darker counts as covered),
  whatever covered it, with depth or without, opaque or blended; the four scene texels under each mask texel are
  averaged, so a rope or a leaf thinner than a mask texel takes its part. A glow sprite drawn over the sky only
  brightens it and keeps it open. The world is the scene where it ends: at the first screen-space draw into the
  scene after its 3D (the marks and bars a game draws over characters before it asks for the post chain; the shim's
  `Device::end_world` copies the scene there, `PostChain::CaptureWorld`) or where the post chain runs, whichever
  comes first; an interface over the sky throws no ray. That copy cuts the scene's pass: the world is whole only
  there, and what follows is drawn over it into the same samples. It is made only in the frames that show the shafts.
- **The rays** (`fs_fx_shaft_blur`): the source smeared towards the light's place over `length` of the way in
  `sun_shaft_samples` taps weighted e^(-falloff t), normalised, times the intensity, and faded in over the first
  `near_fade` metres of the scene's depth. Over the sky only what the occluders make of the source is kept: the even
  glow the shown share of the source would gather is taken out, so a clear or a fully covered light draws no veil.
  The shown share is the source as shown over its shape alone (the mask's r and b), summed over the source's box in
  the same frame (`fs_fx_shaft_columns`, then `fs_fx_shaft_share` into one texel): bilinear taps on the mask's texel
  corners two texels apart count every texel once, so it changes texel by texel as a leaf, a rope or a trunk crosses
  the source; the rays over the sky grow with
  the covered share c as k (2 - k) of their full strength (the excess over c), k = 10 c up to 1: from nothing at a
  clear light, full once a tenth of the source is covered, with no step and no kink. Over palms, rigging and land
  the gathered light shows by the open share at the pixel.
- **The composite** adds it times the light's colour (a low sun reddens toward (1, 0.52, 0.22), the moon is cold) to
  the scene before its highlights are expanded, in both tone chains alike. The strength fades as the light leaves the screen and nears the horizon (effects.cpp
  `Host::shafts`); none with the light behind the camera.
- **Data**: the atmosphere's `light_shafts` section (`enabled`, `sun_radius`, `moon_radius`, `near_fade`, and per
  period `sun_intensity`, `moon_intensity`, `length`, `falloff`, blended over `transition_hours`). A game whose
  atmosphere has none takes the engine's own (`weather/data/ini/atmosphere.json`, logged).
- **Presets** (`fx_sun_shafts`): «Низкая» none; «Средняя» at a quarter of the scene with 16 taps; «Высокая» at half
  with 32. They need the scene's depth as a texture (`RendererState::scene_depth_read`; a multisampled one only where
  its depth resolves, else none are drawn, logged once) and the composite's light (bloom or the tone curve).
- The light is placed on the screen by the camera the game's renderer sets (`render::SetEffectsCameraView`), not by
  the scene's last draw, which may be one in camera space.
