**English** | [Русский](README.ru.md)

<p align="center"><img src="docs/icon.png" width="128" alt="Seawolves app icon: a sailing ship on a red field"></p>

# Seawolves

Sea Dogs: To Each His Own («Корсары: Каждому своё») and Caribbean Legend on an Android phone and on a Linux computer,
from your own copy of the game.

Seawolves is an unofficial fan port: a touch interface made for a phone and a fork of the open
[Storm Engine](https://github.com/storm-devs/storm-engine) with a new renderer. **It contains no game files** — you
need your own legally obtained copy.

**Status: public beta.** Both games start, play, save and load; neither has been played through to the end yet.
Caribbean Legend and the desktop builds are newer and less tested. Expect bugs and please
[report them](#reporting-a-bug). What is new: the [changelog](CHANGELOG.md).

**Supported game versions:** Caribbean Legend `ver. 2.0.5 (31.12.26)`; Sea Dogs: To Each His Own
`ver. 1.7.3 (26.11.21) x64`.

<p align="center"><b>Sea Dogs: To Each His Own</b></p>

<p align="center">
  <img src="docs/screenshots/interior.jpg" width="800" alt="The captain in the tavern of Saint-Pierre: the tavern keeper behind the bar and a visitor at a table with candles; on screen the movement stick, the action buttons and the location name">
</p>
<p align="center">
  <img src="docs/screenshots/sea.jpg" width="800" alt="A sea fight off Martinique in the afternoon: a lateen-rigged ship with torn dark sails, other ships around it; on screen the squadron's portraits, the minimap with the date and time, the helm, the sail lever and the fire button">
</p>
<p align="center">
  <img src="docs/screenshots/hero.jpg" width="800" alt="The character window on its Skills tab: the hero's portrait, health and energy, his attributes, and his personal and ship skills with their experience bars">
</p>

<p align="center"><b>Caribbean Legend</b></p>

<p align="center">
  <img src="docs/screenshots/caribbean-legend-town.jpg" width="800" alt="Charles de Maure running down a sunlit street of Port Royal: a thatched shed, the church behind its fence, a passer-by; on screen the movement stick, the action buttons and the location name">
</p>
<p align="center">
  <img src="docs/screenshots/caribbean-legend-sea.jpg" width="800" alt="A sloop under full sail off the green hills of Guadeloupe, a stone fort on the shore behind it; on screen the ship's portrait, the minimap with the date and time, the helm, the sail lever and the fire button">
</p>
<p align="center">
  <img src="docs/screenshots/caribbean-legend-items.jpg" width="800" alt="The items window: the equipment slots, a grid of the hero's things and the card of the chosen sword with its weight and damage">
</p>

<sub>The games' graphics in the screenshots belong to their rights holders and are not covered by this repository's
licence ([NOTICE](NOTICE)).</sub>

## What it does

- **Two games, one app.** Each keeps its own saves and settings; they are added and removed separately.
- **Touch controls** on land, at sea and on the world map: a stick, the helm and the sails, aiming, haptics, a left-handed layout.
- **An interface redrawn for a phone** in Russian, English, German, Spanish, French and Italian: the hero, ships, trade,
  the journal, maps, dialogues and settings. Caribbean Legend's has its own colours.
- **Graphics** on Vulkan or OpenGL ES: three quality presets, one chosen for your phone at the start, reworked lighting,
  shadows and water. Caribbean Legend's sky, light, weather and sea follow the game's own data.
- **Saves**: autosaves and quick saves, sending them out and bringing them back. Caribbean Legend's saves from Steam load
  too.
- **Fixes to the game's own scripts** in To Each His Own 1.7.3.
- **Fewer pirates on the world map** by default; Settings → Pirates on the world map brings them back.

## Quick start

1. **Get the game**: Sea Dogs: To Each His Own or Caribbean Legend of the [supported version](#seawolves), installed on a
   computer or as an archive or installer.
2. **Install the app**: download the APK from [Releases](https://github.com/maxyo/seawolves/releases), open it on
   the phone and allow the installation when Android asks.
3. **Import the game**: start Seawolves and pick the game's folder, its ZIP, 7z or RAR archive,
   or `setup.exe` together with all its `setup-*.bin` files. A second game goes beside the first: **Add a game**.
4. **Play.**

The game shows its version in the main menu. Caribbean Legend older than 2.0 is not supported, and a build newer than the
one named above has not been checked yet. Other versions of To Each His Own start too, but without the script fixes.

### On a computer

| System | Download | Needs |
|---|---|---|
| Linux x86-64 | `seawolves-<version>-linux-x86_64.tar.gz` | glibc 2.34 or newer, Vulkan 1.1 or OpenGL ES 3.0 |
| Linux ARM64 | `seawolves-<version>-linux-arm64.tar.gz` | the same; not tested on ARM64 hardware yet |
| Windows | not in the current releases | an old test build: [1.0.0-alpha.2](https://github.com/maxyo/seawolves/releases/tag/v1.0.0-alpha.2), tried only under Wine |

Unpack the archive from [Releases](https://github.com/maxyo/seawolves/releases) and start `./seawolves`. Its launcher
keeps the list of your games: choose a game's folder or drop it on the window. `./seawolves --game <game folder>` starts
a game at once. The game's folder is only read. More in `README.txt` inside the archive.

## Requirements

| | To Each His Own, minimum | To Each His Own, recommended | Caribbean Legend |
|---|---|---|---|
| Android | 8.0 | 12 or newer | 12 or newer |
| Processor | 64-bit ARM | 64-bit ARM | 64-bit ARM |
| RAM | 4 GB | 8 GB | 12 GB |
| Free storage | 15 GB | 20 GB | 55 GB |
| GPU | mid-range of 2021 or newer | flagship of 2023 or newer | flagship of 2023 or newer |

Caribbean Legend is a much heavier game, and its column is an estimate. With less memory its large towns are shown with
coarser textures and may not fit at all.

<details>
<summary>GPUs in detail and what was tested</summary>

This table is for To Each His Own.

| GPU family | Minimum | Recommended | Too slow |
|---|---|---|---|
| Adreno | 642L, 644, 660, 710, 720 | 740, 750, 830 | 610, 612, 618, 619 |
| Mali | G68 MC4, G610 MC6, G615, G715 MC7 | — | G52, G57 |
| Immortalis | all | G715 MC11, G720, G925 | — |
| Xclipse | 530, 540, 920 | 940, 950 | — |
| PowerVR | D-Series DXT-48-1536 | — | GE8320, GE8322 |

- The game draws with Vulkan 1.1 where the phone's driver is fit for it and with OpenGL ES 3.2 otherwise.
- On the minimum it runs at the Low preset; the recommended GPUs run Medium or High.
- To Each His Own takes 0.6–1.1 GB of RAM and 12.7 GB of storage for the game, plus up to 2 GB of caches.
- **Played**: Galaxy S24 (Adreno 750), Xiaomi 15 Ultra (Adreno 830), Pixel 10 Pro (PowerVR D-Series, OpenGL ES).
- **Start, a loaded save and the presets measured**: Galaxy S23 (Adreno 740), Galaxy S21 (Adreno 660), Galaxy A56
  (Xclipse 540), Pixel 8 (Mali-G715), on Android 12 and 16.
- **Not supported**: Galaxy A12 (PowerVR GE8320), 2–5 frames a second.
- Everything else in the table is an estimate from public GPU benchmarks, not a measurement.

</details>

## Good to know

- **Uninstalling deletes the games and the saves.** Send the saves out first with **About → Send a save** and bring
  them back with **Restore a save**.
- **Updates** install over the previous release and keep everything.
- **Download** in the app fetches a copy you are entitled to from your own torrent file or magnet link. The app
  has no links to the games.
- **Texture processing** (Settings → Sound & graphics): Normal maps, Parallax and Texture upscaling ×2, off by
  default. The phone makes them from your game files.
- **On a computer** the graphics are at full quality by default. Every effect has its own row in the game's own options
  screen; the same options are in that game's `engine.ini`, listed in
  [engine/README.md](engine/README.md#graphics-options).

<details>
<summary>Verifying the download</summary>

```sh
sha256sum --check SHA256SUMS
apksigner verify --print-certs seawolves-<version>-arm64.apk
# Signer #1 certificate SHA-256 digest: 31c67a4b0d1471f1e800dc498b07b0c65d5268167bfc7b578fb8dd5f6e7879ea
```

`SHA256SUMS` names the desktop archives too. Every release APK is signed with this one key. A build from source is
signed with another key, so it cannot update a release and a release cannot update it.

</details>

## Reporting a bug

In the launcher open **About → Share a report** and attach the file to a new
[issue](https://github.com/maxyo/seawolves/issues). If the bug depends on a save, add it with **Send a save**.
Security problems: [SECURITY.md](SECURITY.md).

## Plans

No dates and no promises: an iOS port, a mod manager, other games of the Sea Dogs series.

## Building

On Linux with JDK 17, Python 3.12+, CMake, Ninja, a C++ compiler, FFmpeg, curl, unzip, patch, Perl and make:

```sh
git clone https://github.com/maxyo/seawolves.git
cd seawolves
bash app/tools/android/build_debug.sh
```

The first build downloads the Android NDK and SDK and writes the debug APK to `app/build/dist/`. It needs no game
files. More in [CONTRIBUTING.md](CONTRIBUTING.md), the [application guide](app/tools/android/README.md) and the
[engine README](engine/README.md).

| Path | What |
|---|---|
| `app/android/` | the Android shell: launcher, game import, the game activity |
| `app/mobile-ui/` | the touch interface and its scripts |
| `app/game-settings/` | our settings and their words; the rows added to the games' own options screens |
| `app/script-patches/` | fixes to the game's scripts, as diffs |
| `app/tools/android/`, `app/tests/` | packaging, release tools, checks |
| `engine/` | the native engine: C++, the renderer and its shaders, tests and tools |

## Licence and credits

[GPL-3.0](LICENSE): the engine, the interface scripts and the script fixes are GPL-3.0-only, the rest of the
application GPL-3.0-or-later. Details and the origin of every font, icon and texture are in [NOTICE](NOTICE);
third-party libraries are listed in [engine/third_party/README.md](engine/third_party/README.md).

The engine is a fork of [storm-devs/storm-engine](https://github.com/storm-devs/storm-engine) (`develop` at
`a68f43df`). Thanks to the authors of Storm Engine and of the game for opening their code, and to the storm-devs
community that maintains it and published the game's scripts in
[sd-teho-public](https://github.com/storm-devs/sd-teho-public). Thanks also to Claude and Codex, the AI assistants
that helped write this port.

Dustoff is the studio name under which Seawolves is released.

## Disclaimer

Seawolves is not affiliated with or endorsed by the developers, publishers or rights holders of Sea Dogs: To Each
His Own, Caribbean Legend or the Sea Dogs series; their names and trademarks belong to their owners. The games' content
is not part of this project and is not covered by its licence. The project does not distribute the games: use a copy
you own. The software comes with no warranty.
