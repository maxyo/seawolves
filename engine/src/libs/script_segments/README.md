# Interface scripts attached to a game's program

`script_segments.*` reads a list `scripts.json` (segments in order: file, `core`, requirements, contracts provided or
used, an adapter's bindings, the screens each draws; `sets` of a game's own segments, chosen by its profile's key) and
attaches the segments to every program the game runs (core `script_program.hpp`). Two layers have such a list: the touch
interface's pack (`../ui_host`), and the desktop's settings in the game's options screen (`app/game-settings`, attached
by `src/apps/engine/src/game_settings.cpp`). A build has one of them.

After every `Main` or `OnLoad` the attacher reads what the program offers (`GameSurface`: functions with their
arguments, globals, event handlers, the `Interfaces[]` ini names, files), logs it with its cost, and attaches each
segment on its own: one whose requirements (`fn:Name/n`, `var:`, `ev:`, `interface:`, `file:`, `node:interface#NODE`: a
section of the interface's ini) the game does not meet is not compiled; one that fails is left out with its screens, an
error line naming both; one listed `with` a segment of the game's is attached when a script loads that one, may name
what only it has, and goes with it; one with `standsIn` ({game's function: its own}) answers the game's calls of those
functions in their place (its own calls still reach the game's); a `core` one that fails stops the start. Of the segments providing a contract the first attached
is chosen and the later ones are skipped; one using a contract needs it provided. A binding (an adapter's interface,
nodes (lists or named `nodeSets`) and `data`) whose interface or required nodes the game lacks is off alone, its
provider and other bindings kept; a screen without an interface takes the interface, nodes and data of its capability's
attached binding. Attached segments' globals never enter a save (core `COMPILER::SerializeState`).

`tests/ui_scripts` runs it on the production compiler and VM.
