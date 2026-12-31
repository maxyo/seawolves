# The Android shell

The Java side of the application: the launcher, the game import and downloads, the game activity that hosts the
engine, the settings the engine reads, saves and the diagnostics report. Building and packaging:
[tools/android/README.md](../../tools/android/README.md); checking a build on a device: [TESTING.md](TESTING.md).

## Settings (`GraphicsSettings`)

The settings screen of the portable UI shows the app's preferences on the state channel `appSettings` and sends
them back with «Готово» (UI action `app-settings`); the engine reads them at start and re-applies the graphics
effects at once (the mailbox's graphics reload). They never change the player's game installation. They live in one
file, `files/settings.json` (`SettingsFile`), with the app's few remembered answers (the closed minimum requirements
notice, the asked notification permission): every process reads it fresh and changes it under a file lock, so the
launcher, the game and the diagnostics report always see the same values.

- `fx_preset`: the graphics preset, 0 «Низкая», 1 «Средняя», 2 «Высокая». On the first start the engine measures
  the title scene and picks one (`autoPresetChosen`), again after an engine with a newer measurement version, never
  over the player's own choice (`PresetSource`). The engine reads `fx_preset_auto` (-1 the player's choice, else
  the stored measurement's version, 0 none); the settings screen gets it as a flag and does not send it back. The
  measurement may choose «Низкая» at a lower scene height (`fx_auto_render_height`).
- `texture_quality`: «Качество текстур» 0 Низкое, 1 Среднее, 2 Высокое, applied at the next start; until the
  player chooses, the level of the phone's memory class (`TextureMemoryClass`).
- `texture_normal_maps`, `texture_height_maps`, `texture_upscale`: «Обработка текстур», what the phone makes from
  the game's textures in the background, applied at once, off until the player turns them on
  (`TextureProcessing`).
- `frame_rate`: «Частота кадров», among `FrameRates.offered` for the display (reported as `frame_rate_options`),
  60 by default.
- `pirate_frequency`: «Частота пиратов на карте», the percentage of the game's random world-map pirate events kept
  (20 by default); the script patch of `encounters_map.c` asks the engine for it at every event.
- `haptics` («Вибрация»), `left_handed` («Под левую руку»), `ui_scale` («Размер интерфейса»),
  `hud_transparency`.
- `sun_shadows_every_frame`: «Тени от солнца каждый кадр», 0 by default: the still sun shadows drawn in every frame
  instead of by steps the receivers blend, applied at once.
- `temporal_anti_aliasing`: «Временное сглаживание (TAA)», 0 by default: Arm ASR instead of the preset's
  anti-aliasing, applied at once; needs Vulkan with compute shaders, else the preset's stays.
- `sea_reflections`: «Отражения в воде», -1 by default: the preset's level; 0..3 low, medium, high, full
  (`fx::SeaReflections`, the sea's README "Reflection") on every preset. Applied at once.
- Debuggable builds only: single `fx_*` and `render_*` overrides (`AppNames.DEBUG_KEYS`, each kept only at a value
  the settings screen offers, -1 = the preset's value) for bisecting rendering problems on a phone.

The graphics API the engine's device runs and why is recorded for «О программе» (`renderBackend`), not sent to the
settings screen. `engine/tools/android/app_contract.json` lists every key, fact and override; both sides name them
only through the classes generated from it (`AppNames`, the engine's `app_ui_names.hpp`).

## Games (`GameLibrary`, `GameStorage`, `ResourceImporter`)

The games are folders of the app's external storage: `game`, the one of the versions with a single game, and
`game-<key>`, one per import. The list, the chosen game and each game's folder of saves and settings are the engine's
(`platform/app_games.hpp`, over JNI in `libstorm_archive`); where everything lives: `engine/README.md`, "Where files
live". An update of the app moves neither a game nor a save.

One transaction at a time changes the storage (`ResourceImporter`; its working files are the hidden `.game-import-*`):

- An import fills `stage`, checks it, writes the journal (`N` and the new folder's name), renames `stage` to that name,
  lists the game and removes the journal. No game that is there is touched; the same exact build is refused.
- A removal takes the game off the list, renames its folder to `trash` and deletes that. The saves stay: the game finds
  them when it is added again.
- A start first repairs what a kill left: without the rename the import is rolled back (a moved download gets its parts
  back), after it the game is listed; a game still whole after a cut removal is listed again. The journals of the
  versions that replaced the one game (`0`, `1`) are still understood.

While the external storage is away the list is only read and nothing is changed. `tests/android_game_library` kills the
app's code before every change to the files, and fails each of them, in all of these.

On a full disk the list cannot be written: the launcher shows the games it finds and says so, «Играть» says how much to
free, and the next look writes the list.

The list says which game a save folder belongs to since there can be several. The saves made before that are the first
game's, but may be another's too; and a game without a title in its scripts comes back from an update as another one.
So «Восстановить сохранение» takes saves from a file, from before the update, or from the folder of any game that is not
on the list, and copies them into the chosen game; they stay where they are.

## Saves (`SaveArchive`, `SaveExport`, `SaveRestore`)

The engine keeps a game's saves as `SaveData/<profile>/<file>` in its player's folder and compares names ASCII-case-insensitively;
`netsave` is not a profile, and the suffixes of its atomic save machinery (`.storm-tmp`, `.storm-bak`,
`.storm-deleted`) are never saves.

«Отправить сохранение» / «Отправить все сохранения» write a ZIP whose every entry is one save file named
`<profile>/<file>`, with the save's modification time as the entry time: no folders, no game data, no manifest.

«Восстановить сохранение» takes such an archive or one bare save file. It first stages every save in the cache and
checks with the engine's own reader that it is a whole save (header, state and description unpack: the game judges
the state itself at the load), so nothing reaches `SaveData` before the whole file is known to be good; then
it writes each save as the engine does (a hidden `.storm-tmp`, synced, renamed over the name, the folder synced). A
save goes to the profile its archive entry records, else to the profile of the last new game, else to `Player`.
Profiles and names are matched the engine's way, so an existing `player` folder takes the saves of `Player`, and a
save whose name folds like an existing one is a conflict the player answers.

## The engine's mailbox (`MobileMailbox`)

The engine thread takes the activity's messages once per frame (`GameActivity.deliverMobileActions`: one typed
native per message). Every message is either STATE (the latest value of a key the engine must end up with: audio
focus, graphics reload, the UI's HUD declarations; a newer one replaces the queued one and a purge never removes it)
or COMMAND (input for the screen it was made on: a tap, a camera step, Back; a purge, when the game loses or changes
its screen, drops it).

## The diagnostics report (`DiagnosticsReport`, `DiagnosticsExport`)

«Поделиться отчётом» writes one text file: build, game, device, GPU (an EGL probe), graphics settings; the
renderer facts the engine recorded (device and caps, backend and why, effects support and preset, frame pacing); the
system's exit history of the app's processes (reason, status, importance, pss/rss, description; an ANR's trace head;
for a native crash a line that the system's trace is not included); for the latest game process and the ones before
it, labelled with its start, pid and how it ended, the engine's facts of that session (`facts.log`: one JSON record a
line with its kind, group and level, engine `diagnostic_facts.hpp`; periodic summaries thinned evenly within a budget,
errors repeated word for word folded) and the tails of its log files; and the app's own logcat lines. The report
reads kinds and levels, never the wording of a log line. The launcher reads one of them itself: a native crash whose
process recorded `fact.gpu_out_of_memory` is told to the player as a want of graphics memory, in release builds too.

«Подробная диагностика» on the About screen (off by default; `diagnostics_detailed` in the settings file) turns on the engine's costly diagnostics for a report (engine
renderer_bgfx/README.md, «Diagnostics»); the report's Build section says whether it is on.
