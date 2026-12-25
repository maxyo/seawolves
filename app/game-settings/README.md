# Our settings and the games' own options screens

`settings.json` is the one list of the settings a player sees, with their words in six languages. Two screens take
from it: the options screen of a game on the desktop, which the engine extends with rows of ours, and the touch
interface's settings screen (its words: `../mobile-ui/design/build.py`). A game's files are neither changed nor copied:
the engine adds our nodes to the screen's layout in memory when the screen opens
(`engine/src/libs/xinterface/src/screen_additions.hpp`), and our script is attached to the game's program beside its own
(`engine/src/libs/script_segments`), or, in a game that loads the screen's script with the screen, with that one.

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

## languages/<name>.json

The same texts, by their string names, in a language that only some games have; the name is the game's own for it. Every
text is there but those that are alike in all the languages of `settings.json`. In a language with no file the screens
of ours are in English, and the log says so.

## screens/<name>.json

One layout of one game's screen. The engine uses it only when that screen's ini has every line named here, each exactly
once; otherwise it adds nothing and logs what differs. A line is named by a pattern of its whole `key = value` text
(`*` is any run of characters).

| Key | What it says |
| --- | --- |
| `screen` | the ini file of the game |
| `script` | the header written with the rows and pages for the screen's script |
| `edits` | per section of the game's ini: `expect` (lines the layout relies on), `remove`, `replace` (pattern to line), `move` (pattern to a section of ours); `{tab1}` and `{page1}` are the names of ours |
| `window` | the window of the game our nodes belong to, unless a page or a node says its own |
| `windows` | windows of ours, closed until the script opens them |
| `above`, `below` | the nodes the keys go to from a page's first row up and from its last row down; a page may have its own |
| `top` | where a page's first row stands |
| `style` | how a tab, a heading and each kind of row look as the game's own nodes, with the height of a row (`step`); `kind`: what the script takes the row for, when the look has a name of its own |
| `nodes` | nodes of ours that are no row: a panel, a button |
| `rows` | rows of the game that stand for a setting of ours: the script's side of them, `nodes` naming the part each node of the game plays |
| `idle` | rows of the game this engine has nothing behind, by the node the keys stand on: shown grey; `hide` names the nodes of the value |
| `pages` | groups of rows, below |

A page is a tab (`tab`), either with rows of ours or with the game's own `nodes`, or a named group of rows among the
game's (`name`), whose `group` is what one «Apply» or «Cancel» of the game covers and whose `names` are the numbers its
look asks for. A row is a look of `style` with the setting's name (one or two in a row, a text up to the next one or to
`right`), a `heading` or a `space`; beside the name it may give its own `label`, `hint`, `values` and `needs`, for the
strings the game already has.

A page's rows, their nodes' names (`GS_<SETTING>`) and the way of the keys through them are written by the packager.
