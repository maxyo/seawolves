# Scene sweep

Loads every scene of the game in parallel headless engines and reports the scenes that
crash, log script errors, miss textures or models, time out or render a black/blank frame.

**On demand and engine-only.** A deliberate command for engine and renderer work. It is not
part of per-push/PR CI, pre-commit hooks or any other automatic check, and must not be added
to them: a full sweep takes tens of minutes of CPU and needs the player's game files.

`inventory.py` derives the scenes from the game's own scripts (locations, the sea around every island, plus
special scenes: main menu, new-game intro, night, fights, the game's own save and load of the first town,
underwater, sunrise/sunset, night sky, sea battle,
boarding, an open-sea duel, world map, storm). `python3 tools/scene_sweep/run.py --game <game dir> --list` prints the counts by
category. The engine built with `-DSTORM_SCENE_SWEEP=ON` (never shipped) runs `scene_sweep.c` when
`STORM_SCENE_SWEEP_DIR` is set; `run.py` shards the scenes over engines, each with its own Xvfb display, a
hard-linked copy of the game that gets only the sweep's own scripts (`scene_sweep.c`, a scenario), and its own
player's folders (`XDG_*` in the run directory: the engine's `engine.ini` with the sweep's settings, the boot save,
the caches, the logs, at the places `engine --folders` names). The engine runs as a player's does: `--game`, the
layers installed beside it (its techniques, the desktop script fixes; `../../README.md`, "Where files live"),
nothing written into the game.

The fights on a boarding deck are swept only through the game's own boarding (`boarding:<island>`): a deck entered by a
plain location load lacks what the boarding sets up from the running sea (its weather, the sea moved to the land
layers, the land interface), so its scripts report weather that was never created and the picture is not the deck's.

A location the game shares between towns (`MustSetReloadBack`: rooms, store houses) takes its town and its way back
from the location the hero walks in from, so the sweep enters it as a player does: at the first other location with a
door there, then through that door.

The calls that differ between the games' scripts are in small files `run.py` joins into `scene_sweep_game.c`,
chosen by what the game's scripts define: the main menu's new game (`menu_by_command.c`: `ProcCommand` takes
"New"; `menu_by_node.c`: the `NEW_GAME` node) and the weather of an hour (`weather_by_name.c`: `SetNextWeather`;
`weather_by_hour.c`: the weather follows the time, `Whr_IsStorm`). A game that begins at sea gets its first
window closed and takes the first location the sweep enters as the place the sea scenes return to. A sea scene, and a
land scene after the sea, first lands the hero there, as a player comes ashore before walking in: that landing is a
result of its own, `home:<location>`, so what the home location reports is not counted against the scene.

While a sea, world map or location scene settles, a window the game raises (a tutorial, the map's encounter card) is
closed as the player's Escape closes it: it stops the game's time, which the waits count. One the game does not let the
player leave (an encounter that cannot be skipped) fails the scene by name instead of a wait that cannot end.

## Running

Needs a Linux host engine configured with `-DSTORM_SCENE_SWEEP=ON`, Xvfb, Pillow, a GPU driver and VirtualGL
(or `--render vulkan` / `--render llvmpipe` / `--render lavapipe`) and the game files. `--out` must be on the same filesystem as
`--game`. Pass the real game folder: a `--game` holding symbolic links is refused; a read-only `--game` works and
is checked to be unchanged after every engine run. The sweep copies the engine binary and its `layers` at start, so
the build can go on while it runs.

```sh
python3 tools/scene_sweep/run.py --game <game dir> --engine <build>/engine --out <report dir>
```

- `--jobs N` parallel engines (default: half of the idle cores, capped at 2 GB of free memory per engine);
  `--single-session` one engine without retries in `--only` order (with `--jobs 1`).
- `--only PATTERN...` scenes by shell pattern on `kind:name` or by category (`'loc:*_town' tavern map:world`).
  Some scenes are only taken when a pattern names them: the wading scene of every shore but the first
  (`wade:Shore29`, `'wade:*'`) and the midnight scene of every location but the first of its type
  (`night:Beliz_town`).
- `--smoke` one scene of every category (a few minutes; the quick check before a full sweep).
- `--fail-fast` stops at the first failing scene.
- `--failed` reruns the previous report's failures; `--changed` only scenes whose scripts or models changed
  since it, plus its failures; `--baseline report.json` fails only on scenes that pass in that report.
- `--variants 'fx_preset=0;fx_preset=2,fx_bloom=0'` captures every scene once per option set (see below).
- `--render gles-gpu|vulkan|llvmpipe|lavapipe` (default `gles-gpu`); `--virtualgl DIR` (or `STORM_VIRTUALGL`) for
  `gles-gpu`; `--gl-threads` llvmpipe rasteriser threads.
- `--save FILE` boots every engine into this save (hero on land) instead of a new game; used by
  `tools/ci/boot_stage.py`.
- `--scenario NAME` (with `--save`) applies the test scenario `scenarios/NAME.c` while the save loads; the scene
  `scenario:NAME` waits until it has saved its game, copied to `<out>/saves/` ([scenarios/README.md](scenarios/README.md),
  `scenarios.py sweep` runs several).
- `--texture-cache DIR` keeps the transcoded textures and baked maps between runs (engines may share it).
- `--device-memory MB`: the budgets (textures, ×2 upscaling) of a device with that much memory, not of this computer.
- `--memory-limit MB`: a scene whose load takes more, the process and the GPU together until 30 s after it, fails (with
  `--settle 30000`; `load_memory_mb` in the report).
- `--program-cache DIR`, `--script-cache DIR` keep the program/pipeline and compiled-script caches between runs
  (`--jobs 1`).
- `--relief-models DIR` relief networks (default: `relief_models_path.txt` beside `--engine`, made by
  `ninja storm_relief_model_files`); without them no relief map is made.
- `--timeout S` seconds without progress before an engine is killed (default 240); `--settle MS` render time
  before each capture (default 300; raise it with `--only` and `--jobs 1` for performance measurements).
- `--size WxH` (default 1280x720), `--lossless` PNG shots, `--keep-work`, `--detailed-diagnostics` (engine.ini
  `diagnostics_detailed`: with the variant option `fx_gpu_profile=1` the effects profile has the GPU time per view).
- `--wind SPEED,ANGLE` the wind (m/s, the game's angle in radians) every scene gets (before its sea loads, the world
  map's hand-over cleared, and held through its settle): the game draws the wind at random per load, and the sea's
  waves and whitecaps follow it. Without it `wake:*` and `duel:open` hold 14 m/s towards +z. The report records the
  wind each capture had (`wind`).
- `--duel DISTANCE,BEARING,HEADING,ENEMY_HEADING` `duel:open`: the hero's ship and an attacking enemy in the open sea,
  that many metres apart, the enemy at that bearing from the hero's bow, both headings off the wind (degrees; 0 runs
  before the wind, 90 has it abeam). Default `300,90,90,90`.

A scene fails on a crash, a timeout, script errors, missing textures or models, error-level log lines, a fader
that never goes, or a picture that cannot be the scene (black, unlit lower half, HUD not drawn, identical to the
previous scene; on a touch build "HUD not drawn" is the HUD's own report in ui.log, not pixels). Output in `--out`: `report.json`, `summary.txt`, `shots/` and contact sheets in `contact/`.
Keep reports out of the repository.

**Known defects of the game** that the engine reports correctly but cannot fix (we never ship or patch game data or
scripts) are listed in `../known_game_defects.json`, keyed by the game profile the engine reports at start (`profile`
in events.log): a script error by its file, our message (never the game's script text) and its line, or its function in a
game that is still updated (the lines move with every update; the sweep reads the function from the game's script), any other line by
its text, each with its scene pattern (or a list of them) and the proof; its texture entries are the engine's (the renderer logs no error
for them), and so are its placeholder entries (an object whose colour is still the game's test board: the engine draws the
texture the entry names instead and says so in one warning per model). A scene whose only problems match its game's entries is reported `KNOWN`. Remove an entry once its cause is
gone.

A location without models is not swept: it is no place (the main menu's stand-in, the template the fort's boarding
fills). A load that fails ends that engine (Caribbean Legend goes back to its main menu): the scene fails with that
cause and a fresh engine takes the scenes left.

## Variants

Every `fx_*` option of `EffectsOptionNames()` (`src/libs/renderer_bgfx/src/effects/effects.cpp`) and the texture
processing keys `texture_normal_maps`, `texture_height_maps`, `texture_upscale` (0/1) can be set in a variant; an unknown name or value fails the scene. A variant is captured once its own settings draw; background
products are reported in `report.json` (`background`) unless the variant waits for them:

- `wait=upscale` the neural ×2 textures (`texture_upscale=1`), `wait=relief` relief generation, `wait=bakes` the
  bake queue (town light, visibility, AO volume, far LODs); repeatable.
- `hour=<h>` (0..24) shows the variant at that time of day.
- `weather=clear|cloudy|rain` sets the day's weather in the game's own weather state, the same in every run (the game
  draws a day's clouds and rain at random): no clouds, the densest dry day its scripts draw, or its second rain type
  all day. Only for a game that makes its weather from the hour (`weather_by_hour.c`); elsewhere the scene fails.
- `look=<degrees>` (0..360, locations): instead of following the hero, the camera stands 6 m above him and 4 m behind
  and looks towards that azimuth (from +x towards +z), at a point 25 m ahead and 4 m above his feet.
  With `look_up=<degrees>` (-89..89) it stands 1 m behind him at eye height (1.7 m) and looks along that azimuth
  raised by that elevation (under a tree: its crown from below); `back=<metres>` moves that eye back along the view,
  through the hero's eyes (`look_up=-15,back=3.5`: about the game's follow camera).
- `at=<group>.<locator>` (locations): the hero stands at that locator of the location (e.g. `at=reload.reload7`, the
  church door), the place `look=` then views from; a locator the location does not have fails the scene.
- `pos=<x>/<z>[/<y>]` (locations): the hero stands on the location's walkable ground at that point, on the floor
  nearest the height `y`, which is at or under that floor (the teleport only lifts him; without it the lowest floor),
  for places no locator marks; not together with `at=`.
- `above=<metres>` (sea scenes): the free camera stands that high over the water above the hero's ship (with
  `away=<metres>`, that far back from it, a negative one ahead of it) and looks along `look=` from the ship's bow (clockwise from above) raised by
  `look_up=` (-89: straight down); it follows the ship; its event in `events.log` records the ship's heading (degrees, the game's `ay`), so that `look=` can be
  aimed at a known direction (the light's azimuth less that heading). A variant without it has the game's camera; there `look=`
  alone turns the ship camera to look that way from the bow (the aiming camera takes the board it looks at).
- `press=<control>` (repeatable): once the variant draws, the key the game binds to that control
  (`objControlsState`) is pressed and released on the engine's display with `xdotool`, as the player presses it, e.g.
  `press=FireCamera_Set` (the aiming camera), `press=CannonsRange`, `press=Ship_Fire`, `press=CannonTargetSwitch`.
- `tick=<ms>` (locations): the game's time, frozen for the variants, runs that long before the variant settles, then
  stands still again: `tick=0;tick=1600;tick=1600;tick=1600` shows a place's surf at four phases 1.6 s apart.
- `after=<ms>` captures the variant that long after it draws instead of `--settle`: at sea time goes on between
  variants, so `press=Ship_Fire,after=0;after=400;after=400` is a series of a volley. On the world map every
  capture records the ship's position (`map_ship`), and a press there must move the ship: `--only map:world
  --variants 'after=0;press=Ship_SailUp,after=1500'` (TEHO: `press=WMapShipSailUp`) sails for 1.5 s and fails if the ship stood still.

In locations game time stops from the first variant on, so every variant shows the same picture (unless it ticks). A/B: switch one
product per variant over the same preset, e.g.
`--variants 'fx_preset=2,wait=bakes;fx_preset=2,fx_shadows=0,wait=bakes'`.

## Renderer

- `gles-gpu` (default): OpenGL ES on the host GPU under VirtualGL (NVIDIA's EGL cannot initialise on Xvfb).
  VirtualGL is supplied by the user, never fetched or committed: `dpkg -x VirtualGL_3.1.5_amd64.deb ~/vgl`
  (wxWindows Library Licence), then `--virtualgl ~/vgl`.
- `vulkan`: Vulkan on the host GPU, presenting into Xvfb directly.
- `llvmpipe`: OpenGL ES on Mesa llvmpipe (CPU), for hosts without a GPU.
- `lavapipe`: Vulkan on Mesa lavapipe (CPU), for hosts whose GPU is busy or missing: profiles of the engine's own
  threads (instructions, allocations, renderer counters) that do not depend on the GPU.

The GPU device nodes must be accessible to the user (`/dev/nvidia*` or `/dev/dri/renderD*`). Each engine's
renderer is checked against the mode before the first capture; a mismatch stops the sweep.
