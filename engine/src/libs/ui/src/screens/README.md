# Screens: game interfaces in the portable UI

The engine describes every open game interface as an `InterfaceModel`
(`include/storm_ui/interface_model.h`): the interface id and its widgets in reading order.
`Host::SetInterface` routes the model to a *screen* that turns the widgets into the props of a pack screen (`<s-…>`,
the application's `mobile-ui/design/screens/<name>/`) and component events back into engine actions.

Every game interface is drawn by a *script screen* (`script_screen.h`): the touch interface's scripts
(`app/mobile-ui/PROGRAM/interface/touch`, its README) attach one per capability (`Host::SetScriptScreens`); the router
admits its nodes, its script builds the view through the engine's VM side (`storm_ui/script_screens.h`, engine
`src/libs/ui_host/README.md`) and binds the events it answers; `script_props.h` reads the view where the VM holds it
(`ViewNode`, no copy) and converts it once to the pack screen's props by their types and, for a `json` prop, by its
`shape` in the spec; the elements compare those with what they hold and change only what differs. An interface no capability names gets the
generic layout, a script screen too (`universal/generic.c`, interface `*`); without it attached such an interface is
closed with an error line. The application's own screens (`app:launcher`, `app:downloads`, `app:about`, routed from
the platform host's "launcher" channel) are C++ (`launcher.cpp`): they run before any game script exists.

```text
engine ──InterfaceModel──▶ Router ──admission──▶ script screen ────────────┐
                                   └─(no capability)─▶ generic layout ─────┤─▶ props ─▶ <s-…> in the pack
engine ◀──────Action {screen, opening, node, index, verb, value}──┘◀─ events (id, verb, value)
```

| File | What |
|---|---|
| `admission.h` | which nodes of the window a screen is given: `NodeRule`, `Admission`, `Admit` |
| `screen.h` | the runtime's types: `Screen`, `Bindings` (events, actions, modals, predictions), `StateConsumer`, `EventNumber` |
| `router.cpp` | the router: admission, extras, the request ledger, predictions, modals, state channels |
| `registry.cpp` | the C++ screens by id (the `app:` screens) and the state consumers |
| `script_screen.*`, `script_props.*` | a script screen on the router; its view to props, the game's pictures as the pack draws them |
| `deal.*` | the amount draft behind the `UiDeal` native |
| `app_settings.*` | the application's settings: the options' table (`UiState("appOptions")`), the draft, the consumers of `appSettings`, `renderCaps` and `gameSettings` |
| `menu_states.cpp` | the menus' state consumers: the death picture as the `game_over` model, the title's intent note, the load and save failure alerts |
| `dialogue.cpp` | the dialogue's fixture JSON (`Host::SetDialogue` takes the typed state) |
| `launcher.cpp` | the application's own screens and the "launcher" channel |

## A C++ screen

Only an application screen is C++. A class derived from `Screen` (`screen.h`): `Component()` → `"s-<name>"`;
`Nodes()` → the nodes it draws with their types (`"a|b"` alternatives, `NAME*` prefix, `required`); `Build(admitted,
bindings)` → the props, reading widgets with `admitted.One/All/Rows/Label` and binding every interactive element by
its id (`bindings.Forward`, `On`, `Send`, `Back`, `Modal(id, cancel)`, `Ignore`, `SendHost`). Registered in `kAppScreens`
(`registry.cpp`) with its `app:` id; checked in `tests/` with a synthetic model. A game interface is a script screen:
"Adding a screen" in the touch interface's README.

Element ids: an event carries the id of the nearest ancestor that has one. Components
inside lists report under the list's id with their own verb (`goods row 3`,
`goods change 150`); header parts report under `header` (`section ship`, `subject-next`),
its buttons as `header-back`, `header-close`; the subject sheet's rows report as `header-subject-<id>` (the row's id, its place without one).
Debug and contract hosts (`Config::show_errors`, `check_taps`) check every tap the drawn
screen offers (`Behavior::Taps`: each press part's `data-action`, `click` for the component) against
the bindings when it is drawn: one that maps to nothing is an error then, not first when tapped
(`tests/taps_check.cpp`; the pack contract reports it for every recorded model). The pack contract also crawls:
it makes every tap with a real touch in every state taps reach without the game and fails on a tap that does
nothing at all, a widget action to a node or verb the model does not offer, and a disabled control that still sends
or opens something (`tools/pack_check.cpp`); the application follows the actions into the game's scripts
(its `tests/ui_pack_contract`). A row that only shows something is drawn `inert` (c-list-row, its action and menu
parts still take taps), `rowTap="0"` (c-trade-list) or with `pointer-events: none`, never bound to `Ignore`.
A disabled control's tap reports `refused`; only a handler bound to that verb gets it (one bound to every verb of
the id is its action and does not run), and unbound it needs nothing: the control shook.

A widget action reaches the engine as the `Action` struct itself (`storm_ui/action.h`): `xinterface` refuses one
made on another opening of the interface once, with the reason, and its nodes read the fields. Every one carries a
number of the request ledger (`src/requests.h`): the engine answers each, applied or refused, and the model after an
applied answer shows it. Logs and checks print one line (`to_string`, `widget:<screen>\t<node>\t<index>\t…`):

| verb | value | printed |
|---|---|---|
| `press`, `left`, `right`, any other | empty | the verb |
| `select`, `activate`, `open`, … | row identity | `verb@<opening>:<row id>` |
| `toggle` | `1` / `0` | the value |
| `edit` | the text | the value |
| `set` | slider position | `set@<opening>:<position>` |
| any, with `guard` | — | `guard@<opening>:<guard row>\|…` |
| `back` without a node | — | `back` (an engine command) |

## What the router does for every screen

- **Admission.** All REQUIRED nodes present with their types → the screen. A model missing one is held hidden for
  the first second of the opening. After that, at the screen's first opening in this game, the window is not one the
  screen was made for: one error line names the screen's binding and each node with the type expected and the type
  found, and the generic layout draws that window until the script screens are set again. A screen that has drawn
  its window before and is refused later fails that opening only (below). Mark nodes REQUIRED only when every way the
  game opens the interface has them.
- **A failed screen.** A screen that throws in its build, a tap, its back or a text answer (a script error, the
  adapter's `UiError`, a view its spec refuses), or is refused in a later revision, gives the rest of the opening to
  the generic layout of the same window: the full error in the log, a short note for the player
  (`common.screen_failed`); the next opening tries the screen again. The generic layout failing, and the screen of a
  model the engine makes for a screen of its own (`InterfaceModel::engine`: the dialogue, the death picture, the
  application's screens; a generic layout of it would show an id list, or nothing), close the interface through the
  engine's back with the error line.
- **Extras.** Widgets a screen does not know become rows of the Other sheet (header «⋯»), texts one note: the rows
  are the script's of `kOtherInterface` (`universal/generic.c`); the sheet's opening and reading sheet are the
  router's.
- **Busy until answered.** An event that sent something marks its element
  (`bindings.Pending(id)`) until the engine answers; no answer in 5 s is an error.
- **Incremental update.** Every revision patches the mounted screen in place; scroll offsets and
  pressed parts survive.
- **Nothing is dropped quietly.** Malformed models, a missing pack screen, an event without a
  binding and a state channel without a consumer are error lines and, with `Config::show_errors`,
  toasts.

## Answering a tap at once

Nothing in the UI waits before it draws: no frame is held for the game, and no timer stands between a tap and its
result. Three rules keep that free of flicker:

- **Predict what needs no decision of the game.** A handler that knows what the tap leads to (the tapped row
  selected, the switch moved) says `bindings.PredictThis(view)`: a script screen's `UiPredict`. The router keeps what
  that changes as fields addressed by name and by a list row's `id` (a row's identity; only lists whose items carry
  no id, the screen's own sections, are stepped by place) and lays them over every view built until the ledger says
  the requests the handler sent are shown (and the screen no longer `Await`s) or refused. Shown, they are compared
  with the game's view: a difference is the error line "UI prediction corrected: …"; refused, they end at once; a row
  absent from a build is not marked, and one log line says so when the request ends. Predict only what the game
  cannot quietly decide otherwise; an event without a prediction is not predicted.
- **Do not draw a step.** A model the screen knows to be a step of the game's answer (the store's row selected
  before its amount window, a confirmed deal closed before it reopens) is not drawn: the build returns the view
  it had and says `bindings.Await()` (a script screen: `UiAwait()`). A rule about models, never about time; a
  timeout there only reports a game that never completed the step.
- **The busy mark is feedback.** `bindings.Pending(id)` marks the pressed control busy in the tap's frame.

The flicker check (`../action_trace.h`) judges every tap; its lines carry the tap's latency, and a predicted tap
whose result is not in the tap's own frame is reported ("LATE"), in the pack contract a failure. The tap's own
frame of a predicted tap is its feedback and is not judged as a transient state; the frames after it are.

## UI strings

Screens never contain player text of their own. Texts the game sends pass through; everything
else is a key of the pack's string table (`mobile-ui/design/strings/<lang>.json`):

- scripts: `UiText("trade.price")`; C++: `bindings.Text("trade.price")`, a key kept in a table goes through
  `StringKey("trade.store")` so the pack build still sees it;
- templates: `{{ tr('common.next') }}`.

Add a key to every `strings/<lang>.json` (the design build fails otherwise) with its zone prefix
(`trade.`, `crew.`, `common.`). The generic layout's words of exit, confirm and destructive buttons in all six
languages are in its script (`universal/generic.c`); a language's words go there with its string table, and a case
to `Roles` in `tests/screens_check.cpp`.

## Game pictures in rows

A script's view gives a game picture as its `picture` shape (a row image `{kind, texture}`: `atlas:GROUP/Picture` for
a `pictures.ini` reference — in an item's slot, or as it is for the script's kind `plain` — a portrait, a game
texture) or its `texture` shape (`{texture, uv}` for
`<ui-game-image texture uv [fit="contain|cover"]>`), converted in `script_props.cpp`. Pictures are resolved from the
game root at run time; nothing of the game is bundled.

## State channels

`Host::SetState(channel, json)` carries game state outside interfaces. Implement
`StateConsumer` (`Channel()`, `OnState(json, router)`) and register it in
`CreateStateConsumers()`. The HUD's channels are typed instead: the engine hands over the structs of
`storm_ui/hud_state.h` (`Host::SetState(const HudState &)`); their JSON is the fixture format of tools and
checks, read in `../hud/states.cpp`. So is the dialogue: `storm_ui/dialogue_state.h` (`Host::SetDialogue`), its
fixture JSON read in `dialogue.cpp`. Channel names are listed in the engine's `tools/android/app_contract.json`.

## The HUD

`src/hud` draws the in-game HUD from state channels:

```text
engine ──HudState (hud_state.h)──▶ Hud::Set ──States──▶ Scene::Build ──View──▶ mount (host_hud.cpp)
engine ◀──"<verb>:<value>" (Action, screen "hud")── Hud::Send ◀── Input handlers ◀── component events
```

A scene builds a `View`: the layout scene of the pack's `hud-layout.json`, the props of its
elements by id (an element left out is not mounted), an optional sheet and elements to dim.
`Input::On(id, verb, handler)` binds component events. A layout element may add
`"behavior": "hold"` (reports `down` / `up`) or `"swipe"` (`data` → `data-swipe-*`);
`"toastsBelow": true` keeps toasts below a top status; `"yields": true` leaves a label out while the game's own
notes (channel `gameNotes`) lie over it.

A scene is a script of the touch interface (`app/mobile-ui/PROGRAM/interface/touch/hud/`, its README "HUD
scenes"); `kScenes` in `hud.cpp` names the gameplay modes each one draws and the capability of its script, and
`script_scene.cpp` runs it. The sea scene is still C++ (`sea.cpp`) until it moves. What stays native, because it
runs every frame or every touch move without a script, or is the engine's protocol: the readings laid into a view
(`script_states.cpp`: one table of readings and their formats), the continuous controls (`HoldSet`: helm, held
buttons, the sail lever; the walk stick; the sword wheel; the picker `Fan` with its fold time), an element that
lingers, the geometry the engine is told (the world map's label area), a tapped choice drawn until the game answers
its command (the request ledger), the land menu's select-then-activate and the wait for the scene change a travel
place starts, and the revisions and generations every command carries.

A state in which only readings moved is not built again: `Scene::Follow` puts them into the view shown, and the mount
gets the props that changed (`Mount::PatchHud`). What a script reads of a channel decides (`ScriptState`); `KeepSteady`
answers it without writing that out, so a field added to a state the scripts read must stay in its copy there.

A new channel for scenes: its struct in `hud_state.h` (and `HudState`), its field in `States`, its fixture reader in
`states.cpp`, and its writer for scripts (without its readings) in `script_states.cpp`.

Tests: synthetic states in `tests/states`, a scene check like `tests/hud_worldmap_check.cpp` or
`tests/hud_land_check.cpp` (the script scene on the fixture game's program with the application's pack,
`tests/hud_scripts.h`; `AttachScripts` gives a whole runtime the scripts).

```sh
build/ui-host/storm_ui_shot --pack <app>/build/ui-pack --size 915x412 --density 2 --out land.png \
    --state gameplay=tests/states/gameplay-explore.json --state combat=tests/states/combat-explore.json \
    --state vitals=tests/states/vitals.json --script "wants 96 329; down 1 96 329; move 1 96 280; wait 0.3"
```

## Trying a screen on the build host

```sh
python3 <app>/mobile-ui/design/build.py                       # the pack
cmake --build build/ui-host && ctest --test-dir build/ui-host --output-on-failure
build/ui-host/storm_ui_shot --pack <app>/build/ui-pack \
    --interface src/libs/ui/tests/models/store-deal.json --size 915x412 --density 2 \
    --out store.png --script "down 1 600 216; up 1 600 216; wait 0.3; shot row.png"
```

`--state dialogue=file.json` feeds a state channel instead; script commands
`interface <json>` (the next revision), `text <answer>` (accept the editor request).
Actions are printed as `command widget:store<TAB>TABLE_LIST<TAB>1<TAB>activate@7:…` (`to_string`).
Render at 780×360, 824×412, 961×412, 1024×768 and 1280×800 (`--density 1`) before
calling a layout done. Models in `tests/models` are synthetic; never commit a model
recorded from a game with its texts unless it holds nothing but interface strings.
