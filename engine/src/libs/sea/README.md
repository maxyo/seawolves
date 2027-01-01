# Sea

The sea entity (`SEA`, `src/sea.cpp`): the water's surface, its reflection cubes, the heights ships and everything
else afloat read (`SEA_BASE::WaveXZ`), and the underwater view.

## Wave field (`src/ocean_*`)

The waves are a statistical wave field in the manner of Tessendorf's "Simulating Ocean Water" (2001):

- The sea's settings: a game's own (`Resource/INI/FFTSettings.json`) or, for a game without it, the engine's
  (`data/default_sea.json`, compiled in: `src/default_sea.hpp.in`); one parser reads both
  (`storm::scene_data::ParseFftSeaSettings`) and the log names which. Every game's sea is made from them the same
  way. `ocean_spectrum` (`SeaInput`, `FftSpectrum`): three cascades (macro, main, micro), each a Phillips spectrum
  (Tessendorf 2001) made on its patch in the settings' simulation units (`size` x 0.06), stretched over the water by
  its `spatialScale` with its frequencies kept and sped by its `speed`, its height factor its `intensity` times a
  strength the weather's wind speed gives (7 m/s weakest, 18 m/s strongest), its own `choppiness`; the settings'
  `fft_wind_speed` is the spectrum's wind. The numbers the engine keeps beside the settings are listed in
  `ocean_spectrum.cpp`. The sea stands about the still level at the wind's height, unless the settings take the
  height from the scripts (Script waves below).
  Its main cascade is sampled twice, as those settings expect (`Field::SetMainSampling`, `sea_surface_gpu.hpp`): where a
  smooth noise of the settings' `mainWarpStrength` over cells of `mainWarpWorldSize` pushes the water, and again
  rotated 28 degrees, scaled 0.83 and offset, its displacement turned back, the two weighted normalize(0.55, 0.45);
  its 30 m patch no longer repeats visibly. The CPU (`WaveXZ`, the ships), the vertex shader, the pixel shader's
  slopes and the whitecaps read it the same way; the self-check covers it.
- `ocean_field` moves every wave by deep-water dispersion (w = sqrt(g k)) to the sea's clock and transforms each
  cascade to heights and horizontal (choppy) displacements. The field depends only on the weather's numbers and the
  clock.
- `ocean_waves` folds a spectrum once, when it is built: the field is real and |k| the same at (+-kx, +-ky), so one
  turn (cos w t, sin w t) moves four waves, and waves whose amplitudes add up to less than a float's rounding are left
  out with their columns (the largest cascade of a wind's sea holds a few of its shortest side's). `ocean_synthesis`
  moves and transforms them, rounds the samples to half floats and makes the slopes; dx rides as the imaginary part of
  h's transform, and two columns of dz share one. `ocean_fft` transforms 16 columns at once, each row of them a vector
  of numbers: plain loops of a fixed length, which every compiler turns into vector code on every platform (libavutil's
  transform is vector code on arm64 only, as FFmpeg is built here, and wants the data transposed twice more).
  `sea_ocean_field` holds all of it against the plain sums in double.
- The surface over a point is that of the displaced water landing there: `Field::Height` finds it by Newton steps
  on p + D(p) = x, the same samples and bilinear interpolation the renderer displaces the mesh with
  (`Field::Point`: the displacement and its derivatives, from which the normal). A step that lands farther off than
  the point it left is halved: near a fold a whole one goes to another wave, whose height stood alone as a spike.
- Each cascade's slopes (the height's and the displacement's own derivatives, central differences) are made with its
  samples, for the pixel shader.

### A location's sea

The largest cascade is the open sea's swell: at a storm's wind it stands several metres high, and no harbour or beach
is meant to be under it. The games whose settings make the sea by the wind alone expect it out at sea only: in a
location (`SetSceneLocation`: towns, beaches, decks) that cascade is still, with the crest foam made on it, and the
main and the finest one stand as the wind lets them. A location that stands in the open sea (a main menu's ship) says so
by its attribute `oceanFollowCamera` and keeps all three. Settings whose height follows the scripts (below) keep their
long waves there: the scripts' cap holds them.

### A rocking deck

A location with the attribute `deckRocking.enabled` (read as it loads) rides the sea it stands on
(`location/src/deck_rocking.hpp`): each frame a plane is laid by least squares through the water's height at nine points
(5 m across and 15 m along from the location's origin), and critically damped springs of 1.5 1/s take the deck to its
height (within 0.6 m), pitch (3 degrees) and roll (5 degrees). The location's own world never moves: its models,
characters, collisions, camera and light stay as they are, and the surroundings are drawn with the view of the moving
deck instead (`render::SetEnvironmentFrame`, `render::EnvironmentView`): the sea with its reflections, the sky, the
sun's sprites, lightning and the island behind. What reads the sea's height on the deck (`WaveXZ`) gets it in the sea's
world, up to the ride away. The reflections show the deck unturned, and the temporal anti-aliasing knows only the
camera's own motion.

### Script waves

A game whose scripts set the sea's height per weather and place (`Sea.Sea2.Amp1`, `Amp2` under `Sea.MaxSeaHeight`:
Sea Dogs: To Each His Own sets a harbour's cap at 0.5 to 2, near an island 6, boarding 1.2, the open sea 200) keeps
that height with settings whose `script_wave_heights` is true (the engine's). `MapScriptWaves` keeps what the old
height frames made of the two amplitudes: a significant height of 0.36 per unit (four times the frames' standard
deviation of 0.090) and a still level raised 0.32 per unit of their sum, all scaled down alike when the sum is over the
cap. The scripts pair the first wave with long wave lengths (a swell) and the second with short ones (the chop), so
`BuildSea` lays on the largest cascade a swell of the first wave's length (`Sea.Sea2.Scale1`: its frames tiled every
128 / Scale1 m with about five waves to a tile, a storm's 0.08 giving 320 m) along the wind (JONSWAP, cos-2s spreading
of 16, deep-water frequencies), in place of the wind's long waves, and scales it to the first's height (where it grows,
its lean shrinks by the same factor, so a swell is tall, not folded). A first wave without a scale keeps the wind's
long waves, and the sea reports it once. The next is the chop: the wind's own (a calm keeps the relief the old sea drew
with its bump maps), raised to the second wave's height, its lean kept, so a storm's chop folds into whitecaps. The cap
is the whole sea's height, as the old frames kept it (a land place 0.5, 2 in a storm; boarding 1.2): where the wind's
chop is higher than the cap leaves beside the long waves and the finest cascade, its longer waves are taken out by a
smooth high-pass (amplitude times k^2 / (k^2 + k0^2)) down to that height, never below the second wave's, so a beach's
waterline holds and its ripples stay. The open sea's cap (200) never comes into it. A single cascade carries both; the finest keeps the wind's own ripples, and the wind keeps the shape within each.
Under a cap lower than the wind's whole sea (a harbour, a beach) the place is sheltered: the chop's and the finest
cascade's amplitudes, so their slopes, shrink by the share of the wind's sea the cap leaves, as a short fetch's do; with
the open sea's slopes a harbour's reflection scatters into noise. `WaveXZ`
reads the same field and level, so what floats sits on what is drawn. Of the other Sea2 keys only `LodScale` and
`GridStep` (the mesh) and `Scale1` are read.

### Patterns

The foam's patterns are the game's (`weather\sea\foam_pattern.dds` for the whitecaps and the surf's front,
`foam_pattern2.dds` for the lace, `Water_Caustics.dds` for the caustics) or, where it has none, made at load
(`sea_patterns.hpp`): 256 x 256 tiles that repeat seamlessly, with every mip level. The foam: the borders of two
sizes of Worley cells (1996), pushed by periodic Perlin noise, in broad patches; the lace: thin strands of the same
borders with holes; the caustics: a net of thin cell borders that fade off to either side, brighter in some
stretches. The log names each one made.

## Shore (`src/ocean_shore`, `src/scene_shore`)

The settings calm the waves near land (`fft_shore_fft_full_depth`, `fft_island_waves_*`):

- Its places paint their shorelines: `<folder>_surf.json` in the folder of a location's or a sea island's models
  (`storm::scene_data::SurfMap`): strokes of points with the width of the surf band seaward of each, optionally the
  band's direction, a strength, and whether the water behind the line is calm (`suppressWaves`, how far). The
  location offers its models' folder as it loads them (`OfferSceneSurf`), the sea island
  its own and its land (`SetSceneLand`, from its depth map); both clear them when they go (`sea_scene_shore.h`).
- When the place changes, SEA builds a `Shore` once: the strokes rasterised into 512 x 512 texels over their bounds,
  each texel the plane of the nearest band it lies in (travel seaward of the line over the band's width,
  premultiplied by the stroke's strength, ends faded), and the calm strip it lies in; the island's distance to land
  over its box and 1500 m beyond (Felzenszwalb and Huttenlocher's distance transform). One RGBA32F texture holds
  both for the vertex shader (D3DVERTEXTEXTURESAMPLER1, `sea_surface_gpu.hpp` registers c11..c17).
- On the surface (`Field::Point` and `sea_surface.sh` alike, so `WaveXZ` and the ships read what is drawn): the
  macro cascade times 0.2 within 400 m of land, back to 1 at 1500 m (the settings' curve); all FFT displacement over
  a band from 0.21 on its line to 1 where the band's depth profile (8 m at its outer edge) reaches the settings'
  full depth, back to the open sea over the profile's sea blend; the profile's breaking waves (height, spacing,
  speed, steepness, variation) run shoreward over the band; in a calm strip nothing moves (0.75 m in from its
  edges), and crests pushed into it from the sea are held back. The pixel shader takes the same share of the FFT
  slopes, the breaking waves' slope, and draws no whitecaps in a calm strip. Not drawn: the band's fade with the
  camera's distance (`drawDistance`).
- The surf's foam (the settings' `fft_shore_foam_*`, the surf map's `shoreFoam` over them, but not in settings
  with a swash, which gives the shore its foam instead): the pixel shader draws
  breakers' foam over the band: a lace (`foam_pattern2.dds`, Patterns) born
  behind each breaking wave, drifting shoreward and eroding within its lifetime, and a front on the crest
  (`foam_pattern.dds`), in a band of the profile's depth, lit by the lace's relief. The vertex shader hands it the
  band's depth, coverage and direction, the waves' phase and envelope and the point from the map's centre. With it
  the island's coast foam strands (`CoastFoam`) are not drawn.

### Sea floor

The water look (`shallow_color` per period, `fft_color_depth`, `fft_color_depth_fade`) colours the water by the depth
of the sea floor under it: a location hands the triangles of its ground to the
sea when its first frame is drawn (`SetSceneSeaFloor`): the objects its models' material files mark with `"seabed": true`
(the key the game's floor map reads), not its seabed models as a whole (`<name>_sb`: the game's water over them
stays navy) nor its other models; a place without such objects stays deep (the game's files mark one object); the
`Shore` rasterises them seen from above into 512 x 512 texels over their square extent (widened by 256/255), each
texel the highest surface over its centre and a coverage of 1 (the next block of the shore's texture, register c17).
The vertex shader reads the water's depth there under the displaced surface; the pixel shader shades from the
period's shallow colour to its deep one over the last `fft_color_depth_fade` metres down to `fft_color_depth`, deep
where no floor is mapped. The scene's own depth behind the water stays the opacity's (it also holds hulls and fish):
where the scene behind lies under the water (its floor, seen from above), all of the clear water's share of it shows,
not the refraction brightness's, and the water's brightness does not dim it. The scene behind is added to the
water's own colour in linear light, as the game's colours expect: the water look reads the scene's colour behind it
(`fx_sea_scene_colour`, «Высокая»), since a blend of the display-encoded picture brightens the water's colour
wherever it is not black and dims the floor seen through the edge.

### The scene behind the water

The renderer draws it on its own ahead of the scene, cut off over a plane the sea gives it each frame (`SeaLid`,
`render::EffectsSeaFrame::lid`; the renderer's README, "Under the sea"). No water in view may rise above that plane, or
it would show a hole, and the lower it lies the less of the land and the ships is drawn twice. The highest a wave can be
is metres over what the waves in view are, above a camera near the water in a swell, so the plane is fitted: the long
waves are read on arcs round the eye out to 600 m, the second cascade's too within 30 m, the other cascades' highest and
a margin for the frame's motion are added, and the plane that passes over all of it and lies lowest 20 m ahead is taken;
it may rise away from the eye,
never across the view. An eye among the waves has none. The highest of those crests goes with it: a plane that rises
away from the eye soon passes over the land behind the shore, and what stands over every crest is never behind the water.

## The sea over time (`src/ocean_driver`, `src/ocean_worker`)

`SEA::Realize` hands the driver the frame's time step, the weather's keys and the layout the graphics preset asks
(`storm::render::CurrentEffectsSea`: Низкая 2 cascades of 64², Средняя 3 of 64², Высокая 3 of 128², the option
`fx_sea_cascade_size` 256 on desktops). Three fields take turns: the one drawn and read by `WaveXZ`, and two the
worker thread makes meanwhile, one after the other. The next frame's field is chosen after a frame's draw
(`SEA::AdvanceField`), before the next frame's ships and cameras run, so everything afloat reads the
field the screen shows. The worker makes each field at the sea clock of the frame that starts it, and it is read two
frames later (`Driver::kLatency`): the worker has two frames of game work and draw to finish it, and the game thread
waits only when it falls that far behind. So the height read at a frame (ships, boats, floating objects, the camera)
is the field at the sea clock of two frames before, whatever the threads' timing: two runs with the same frame times
read the same heights. A weather change builds the new spectrum on the worker and eases into it over seconds, from
the frame that reads the field it was built with: the draws are the same, only each wave's amplitude moves from the
old spectrum's to the new one's; the fields share the spectra. While the clock stands (a pause, a
loading) the field made last is read on, and nothing is made or uploaded. A new layout, and any change while a scene
loads, is made at once. The wind: the waves travel downwind; the game's wind angle a blows towards
(sin a, cos a) (its flags and rain), which is the field's direction pi/2 - a.

The frame-work line of the renderer's log carries the worker's milliseconds and the bytes uploaded per new field
(`sea_field_ms`, `sea_field_kb`) and the game thread's wait for the worker per new field (`sea_wait_ms`: a worker
more than two frames behind, a new layout or a weather set while loading).

## Reflection (`src/env_map.cpp`)

The water reflects the scene seen from the camera mirrored in the still water (the field's mean level). Nothing under
the water (a harbour's floor, a pier's piles, the hulls below their waterline) is drawn from that point, so nothing
stands between the mirrored camera and the water to hide what it reflects. The setting «Отражения в воде»
(`fx::SeaReflections`: the effects option `fx_sea_reflections`, the desktop option `sea_reflections`, the Android row of
the same name over the preset's level) chooses what holds the reflection:

- low, every level: the reflection cube (`EnvMap_Render`), six faces of 128 texels clipped at the still level, drawn
  by need within a budget (`cube_schedule.hpp`);
- medium and high: and the mirror (`Mirror_Render`): the game's reflection layers (`SEA_REFLECTION`,
  `SEA_REFLECTION2`: what the scripts put there, the sky, the location's models marked for it, sails and flags; at
  sea the island itself with its forts, in place of a plain model a game puts there to stand for it) drawn every frame, clipped at the still level, into a target of a quarter (medium) or half (high) of the
  scene's size;
- full: and the renderer's mirror of the whole scene (renderer_bgfx README, "Scene mirror"): every fixed-function draw
  of the picture whose lowest point is near the water, characters, hulls, props, plants and the ground, drawn once
  more into a target of half the scene's size, with the oblique near plane on the water. It does not depend on what a
  game puts in its layers.

Both mirrors are drawn by the proper camera at the mirrored point that looks along the mirrored view with the mirrored
up (`storm/render/mirror_camera.hpp`: the same rays, the picture turned over, every draw keeps its winding), their half
angles widened by the cube schedule's margin for the waves' tilt. Under the surface, or while no sea was drawn in the
previous frame, no mirror is drawn. A level the device cannot draw falls to the next one down, with an error in the
log once: full to high when the renderer cannot make its target or view, high and medium to the cube alone when the
sea cannot make its target.

The cube and the layers' mirror are drawn with the game's own look (no sun shadows: the renderer relights only what is
drawn into the game's picture), so neither needs a shadow pass of its own; the whole scene's mirror repeats the
picture's own draws with their lighting and the frame's shadow maps. The pixel shader (`fs_port_sea2.sc`
`seaReflected`) reads them along the reflected ray, bent by the waves' normal: the mirror where the ray lands in its
frame and something was drawn there (its alpha), fading into the cube over its margin; the cube where the waves bend
the ray out of the view, where the mirror holds nothing (the whole scene's mirror leaves the sky to the cube) and
everywhere without a mirror. Through rough water the bent rays leave the mirror's frame more often and the cube takes
those pixels.
Where the cube's depth is captured, the shader judges by it whether a ray meets an object or the sky, whether that
object stands behind the water and how far the waves may bend the ray to it (`seaLookDepthReflection`); each judgement
is made at the four texel centres around the ray and blended bilinearly (`seaCubeJudged`), so it changes smoothly
across the cube's texels rather than in steps of them.

## On the GPU

- The samples, the cascades stacked in one RGBA16F texture (`include/sea_surface_gpu.hpp`), read with texelFetch in
  the vertex shader (`shaders/include/sea_surface.sh` of the renderer): a mesh point of the still water is moved by
  the sum of the cascades' bilinear samples and takes the normal of their derivatives, as `Field::Point`. The field
  rounds its samples to half floats, so `WaveXZ` reads exactly what is drawn (1.6 cm steps at 16-32 m, the storms'
  crests). RGBA16F is sampled by any shader stage in OpenGL ES 3.0 and Vulkan; a device where the vertex stage
  cannot fails the self-check below and the CPU displaces the sea.
- The slopes for shading: per cascade one RG16F texture of the displaced surface's mean slopes along x and z, with
  every level of 2 x 2 averages made by the worker (`Synthesis::Slopes`), sampled with trilinear filtering (RG16F is
  filterable in OpenGL ES 3.0 and Vulkan). A
  pixel shader (`fs_port_sea2.sc`) adds the cascades' means for the normal, so detail finer than a pixel averages
  out instead of flickering.
- Whitecaps, when the settings have them (`fft_sea_foam_*`, `ocean_foam`), made
  this way: per sample of the main cascade the worker takes the Jacobian determinant of the displaced surface (the main
  cascade with the finer one's displacement at the same points, central differences), makes foam where it falls
  below the settings' threshold, and carries the foam on the water from field to field (built up at the settings'
  generation rate, fading at their decay rate). The foam rides in the fourth channel of the main cascade's samples:
  the pixel shader reads it per pixel at the still point (bilinear, as that game reads its foam texture; where a pixel
  covers more than a sample, the value the vertex shader read with the displacement takes over) and draws it above the
  settings' cutoff through the foam pattern (`foam_pattern.dds`, Patterns; red channel),
  faded between the settings' distances, at the hour's opacity and in the hour's foam colour darkened by the foam's
  roughness (the settings' "appearance" per period, blended by the hour's share of each period).
- The long waves' breaking crests, with the whitecaps. The main cascade's waves stop growing at a fresh breeze
  (`FftCascadeFullWind`) while the long ones grow on into a storm, so above that wind the whitecap cover measured at sea (Monahan and
  O'Muircheartaigh 1980, 3.84e-6 U^3.41) that the main cascade cannot make is made on the long waves (`CrestSource`):
  the coarsest cascade's samples whose own surface is squeezed most, that share of them, carried as the whitecaps
  are and held in that cascade's fourth channel. On such a crest the pixel shader shows the main cascade's foam from
  its first trace instead of above the cutoff, through the same pattern and colour; where a pixel covers many main
  samples, on the share of them it shows on (`ShownOnCrests`), so the far crests stay white.
- The waves and foam of the ships' hulls, when a game's settings describe them (the engine's own do not: its hulls leave
  `fx::SeaWakes`' trail of foam) (`fft_ship_wake`,
  `fft_ship_wave_height`, `fft_ship_foam_*`, the periods' `ship_foam_*`; `ship_wake`), built
  this way: per hull one emitter (`BuildShipWakeEmitter`) of the bow's V, the stern's arms and the keel's wash, each arm's
  shape turning from its slow to its fast one between its speeds in knots and rising from its minimum speed, the
  bow's arm following the hull's side as far as the bend's speeds say, and the hull's contact foam along its
  waterline (the eight stations' half beams; `fft_ship_foam_contact_strength` times the foam's strength, within
  `fft_ship_foam_radius`). The square they are drawn into is centred on the player's hull (the camera's focus without
  one), at least the settings' smallest size and 1.25 times the emitter's diagonal; the hulls whose emitters meet it
  go nearest first, at most `render::EffectsShipWake::kMaxEmitters` (more: an error, once). The renderer evaluates
  them per texel into its own target (`renderer_bgfx/src/effects/ship_wake.hpp`, the preset's size; none on
  «Низкая»), in place of its own hull wakes (`fx::SeaWakes`): the vertex shader raises the water by their height, the
  pixel shader adds their slope to the waves' before the normal and lays their crest and contact foam through the
  lace pattern where a place's surf is drawn (the whitecaps' pattern elsewhere) at the hour's opacity in its fresh
  foam colour. A ridge narrower than the target carries (half widths
  under 1.5 texels; a revision of the settings gives half widths of a few centimetres and heights of metres) is
  drawn that wide and as much lower (`sea_wakes_math.sh` `shipWakeCarried`): at its own width it fell between the
  texels and stood on the water as a row of separate spikes. `WaveXZ` leaves the raised height out: what floats rides
  the sea's waves alone. Not drawn yet: the ships' spray (`fft_ship_spray`), the far ships' fade by the mesh's step
  (the raised height faded where the mesh is coarser than four texels), and the water pushed by the hulls as a wave
  simulation (`fft_ship_wake.simulated` with its `contact*`, `outset`, `bowLead`, `bowSpan`, `bowGain`, `sternGain`
  and `pressureHold`), for which the arms stand in.
- The water's look (the settings' "appearance" per period and `fft_deep_opacity` ..
  `fft_horizon_sea_*`), drawn in linear scene units times the scene's exposure
  like the lit materials: the body in the hour's deep colour, its opacity by the water behind (the depth capture),
  times the hour's water brightness and the material brightness (1 - roughness, the whitecaps' and the far water's
  added); the reflected scene (the sea's cube, blurred by the hour's clarity) at the hour's sky brightness, softly
  limited, over it by a weight from the facing to the grazing limit along the hour's Fresnel power, with the normal's
  tilt scaled by the hour's distortion; the sun's or moon's glare (a normalised Phong lobe of the hour's sharpness,
  widened by the normal's change across the pixel, capped); the whitecaps; past the near sea a flat sea's reflection.
  A later revision of the look, told by its keys `fft_shallow_color_radius` and `fft_shallow_color_fade`, also colours
  a location's water by the place: the shallow colour about the world's origin out to the radius (blending over the
  fade before it) whatever the floor there, the floor's own depth only making more of it shallow. It lights the body
  by calm water's share and the sun's light on the level water in place of the material brightness, and keeps the
  reflection whole up to three quarters of its limit.
  The next revision, told by `water_turbid_gain`, states the light inside the water apart from its colours (they are
  multiplied by half of it): what does not come through the water is its own light. Its `fft_lagoon` gives a location
  with a surf map (`SEA::Shallows`; elsewhere the common water) shallows of their own clearness, each channel halved over
  its own way (`seaShallows`), and the light on the floor under them dies out on its way down the same (the renderer's
  `EffectsBedLight`): most of the shallows' colour is the floor's. The waves' slopes bend what shows through
  (`fft_refraction_*`, `seaRefracted`; «Высокая»: it needs the scene's colour behind the water), and with
  `fft_reflection_planar` and `fft_reflection_enhanced` objects within 120 m are reflected at a slant more than the sky
  is (`seaNearObjects`). A place without a floor under the water shows it as deep. Not drawn: the shallows' noise
  patches, sand banks and ripples, the light of the crests, its breakers, whitecaps' spray.
  With `water_follows_light` (the engine's settings) the body is lit by the weather's sky light against a clear
  day's, so a storm's water darkens with its sky. The opacity's depth behind the water is captured from «Средняя» up (`fx::Settings::sea_depth`); without it
  the water is deep. Not drawn: the shallow colour from a baked map of the sea floor, that older look's refraction.
- Before the vertex shader displaces the sea on a device, the sea checks it there (`storm/render/sea_surface_check`
  of the renderer): a fixed field of the same layout through the same shader code, read back and compared with
  `Field::Point`. Until it passed, and for good when it failed (an error in the log), the CPU displaces the
  vertices (`SEA::DisplaceBlock`) the same way.
- The coast foam strands (`island`) float on the same texture: their points move with the water.
