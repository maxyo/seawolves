# Script patches

Fixes to the player's own game scripts, applied by the engine at start-up
(`src/libs/util/include/platform/script_patches.hpp`, called from
`FILE_SERVICE::ScanResourcePaths`). The application never ships game
files: it ships unified diffs against one exact version of a script, and only
for games whose scripts may be redistributed in modified form. The patch sets
live in `app/script-patches/`; the application decides, per fix licence, what
may be packaged, and per fix which platforms apply it (`platforms` in `set.json`).

## Layer

Android: the APK's `assets/script-patches`, read in place like the other layers;
its `manifest.json` (sha256 per file) lists them. Desktop: `layers/script-patches`
beside the engine, written by the engine build with the application's packager
(`../../README.md`, "Where files live"). Without files under `sets/` the layer
patches nothing.

```text
sets/<set>/index.txt        one game version
sets/<set>/<patch files>    unified diffs, paths in index.txt
```

`index.txt`: UTF-8, LF, tab-separated records, first record is the format.

```text
storm-script-patches  1
set       <set id = directory name>  <game>  <version>
identify  <game file>  <sha256>                       (one or more, all must match)
target    <game file>  <base sha256>  <result sha256>  <patch file>
fix       <fix id>  <target>[,<target>...]  <licence>  <source>  <title>
```

`<game>` is the name the game gives itself (`VERSION_NUMBER1` of its `PROGRAM/_LSC_on_off.h`): the launcher says
«not the tested version» only of another version of the same game.

Patch files are `diff -u` output with `--- a/<target>` / `+++ b/<target>`
headers. Lines keep their bytes (CRLF scripts patch as CRLF), hunks apply at
their exact line numbers with exact context, and `\ No newline at end of file`
is honoured.

Allowed targets (`isPatchTargetPath`): `program/dialog.c`,
`program/dialogs/<language>/**` (each language file is its own target),
`program/quests/`, `program/sea_ai/`, `program/loc_ai/`, `program/weather/`,
`program/battle_interface/`, `program/locations/`, `program/interface/`,
`program/characters/`, `program/scripts/PsHero.c` (the rest of `program/scripts/`
stays closed), `.c`/`.h` only; the list grows only when a real fix needs another
directory.
`program/interface/` is also the UI overlay's directory: a file is never both replaced
and patched, so a target the overlay replaces is a damaged layer (`applyLayer` throws).
A file of the overlay that the game has too is bound to that file's version like a patch to its base
(`platform/ui_overlay.hpp`): the layer's `SOURCE.json` gives the sha256 of the game's file it was written for
(`game_sha256`), and over any other version, or unnamed, the game's own file is used and the start log says which.
`program/controls` stays excluded.

## Behaviour

- **Set selection.** A set applies when all its `identify` files match. No
  matching set: nothing is patched and the log says so; other games and
  versions are not told about fixes that were never meant for them. Two
  matching sets: damaged layer. The rule is one function,
  `script_patches::identify`: `applyLayer` calls it at start-up and the
  launcher's archive reader (`android/archive`, discovery) calls it on every
  game copy it finds, so the launcher's «not the tested version» line and the
  engine's choice of set can never disagree.
- **Base mismatch** (a target missing or not the expected sha256): that fix is
  not applied, and neither is any fix sharing a script with it, so a fix never
  half-applies. The player's files are used unchanged. Each unapplied fix is
  logged as an error with the expected and actual sha256, and on Android the
  player sees a one-time notice listing the unapplied fixes (shown again only when the set of
  mismatches changes; `<filesDir>/script-patches/notice-shown`). Base
  mismatches are never fatal.
- **Damaged layer** (bad index or patch file, a patch that does not apply to its
  own verified base, a result with the wrong sha256, two sets for one game):
  `LayerError`. The game does not start and says why; this is an application
  bug, caught by the host checks before release.
- **Memory, not files.** Every applied target is derived at start-up (base and
  result sha256 verified) and kept in memory; the resource index points the
  target at `memoryPath(<target>)`, which no file system holds, and the file
  service serves it from memory (`FILE_SERVICE::ReadVirtualFile`: the compiler,
  `LoadFile`, `_GetFileSize`, `_FileOrDirectoryExists`; opening one as a stream
  is an error). Nothing is written, so a full or trimmed cache cannot stop a
  running game. The start-up log line of the set gives the scripts' count, bytes
  and derive time.
- **Script cache.** The compiled script cache key covers the program tree and
  the patch layer's manifest (`Layer::fingerprint`, `FILE_SERVICE::GetPathFingerprint`):
  a new patch, a new set or a changed player file recompiles.
- **Saves.** Saves store script variables by name and recompile segments from
  the current scripts, so code fixes load into existing games. A fix that
  renames or retypes a global, changes array sizes, or writes new attributes
  into saved objects changes save-visible state and must say so in its
  `save_compatibility` note (`app/script-patches/` in the repository).

## Host tool

`script_patch_tool.cpp` uses the same header:

```sh
c++ -std=c++20 -I src/libs/util/include tools/script_patches/script_patch_tool.cpp -o script_patch_tool
./script_patch_tool check <layer>
./script_patch_tool apply <layer> <game dir> <out dir>
```

`apply` writes the patched scripts to `<out dir>/<game-relative path>` (the scene
sweep copies them into its game copies), rewriting a file only when its text
changed and removing files no longer patched.

Checks: the host check `script_patches` (`tests/script_patches`).
