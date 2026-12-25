# Our settings and the games' own options screens

`settings.json` is the one list of the settings a player sees, with their words in six languages. Two screens take
from it: the options screen of a game on the desktop, which the engine extends with rows of ours, and the touch
interface's settings screen (its words: `../mobile-ui/design/build.py`). A game's files are neither changed nor copied:
the engine adds our nodes to the screen's layout in memory when the screen opens
(`engine/src/libs/xinterface/src/screen_additions.hpp`), and our script is attached to the game's program beside its own
(`engine/src/libs/script_segments`).

`../tools/android/game_settings_assets.py` checks these files and writes the desktop engine's `layers/game-settings`;
`--check` only checks. `scripts.json` lists the scripts and what each needs from the game, in the form of
`../mobile-ui/design/scripts.json`; `PROGRAM/interface/settings/` holds them.

## settings.json

A text is an array, one entry for each of `languages`. `words` and `headings` are texts screens use beside the
settings; a heading written as a setting's name is that setting's label. A setting, under the name the engine knows it by
(`Graphics_ListOptions`, `EngineIni_ListSettings`; `engine/README.md`, "Graphics options"):

| Key | What it says |
| --- | --- |
| `heading` | the heading it stands under |
| `label`, `hint` | its name and what it does; `alone`: the name where no heading says the rest |
| `values` | the words of its values, in the order a row shows them; without them a row shows the number |
| `unit`, `step` | of a number: what follows it, and how far one step goes |
| `needs` | it does nothing while the other `setting` is `not`; `text` says so |
| `unavailable` | why a device cannot do it, when the general words do not say enough |

The screens and scripts find a text by its string name: `settings.<setting>`, then `.hint`, `.alone`, `.needs`,
`.unavailable`, `.v<value>`; `settings.heading.<heading>` and `settings.word.<word>`. The games' bitmap fonts have no «», — and ×: the packager writes
what stands for them there.

## screens/<name>.json

One layout of one game's screen. The engine uses it only when that screen's ini has every line named here, each exactly
once; otherwise it adds nothing and logs what differs. A line is named by a pattern of its whole `key = value` text
(`*` is any run of characters).

| Key | What it says |
| --- | --- |
| `screen` | the ini file of the game |
| `script` | the header written with the rows and pages for the screen's script |
| `edits` | per section of the game's ini: `expect` (lines the layout relies on), `remove`, `replace` (pattern to line), `move` (pattern to a section of ours); `{tab1}` and `{page1}` are the names of ours |
| `window` | the window our nodes belong to |
| `above`, `below` | the nodes the keys go to from the tabs up and from a page's last row down |
| `top` | where a page's first row stands |
| `style` | how a tab, a heading and each kind of row look as the game's own nodes, with the height of a row (`step`) |
| `pages` | the tabs in order: the game's own nodes, or rows of `heading`, `slider`, `radio`, `check` (one or two in a row, a text up to the next one or to `right`) and `space` |

A page's rows, their nodes' names (`GS_<SETTING>`) and the way of the keys through them are written by the packager.
