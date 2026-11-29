# Effects

The `Effects` entity and the `EFFECTS_LIBRARY` natives a game declares for its Effekseer effects (Caribbean Legend's
`Program/particles.c`). Effects are played and drawn through `storm/render/effekseer.hpp` (renderer_bgfx/effekseer).

## Effect ids

`Resource/Effects/effects.json` maps an id to `{"file", "speed", "subframe_update"}`; keys with an empty string are
section titles. An id is case-insensitive. A file ending in `.efkefc` is an Effekseer effect (`resource/effects/<file>`),
one ending in `.xps` a particle system of the `particles` entity. `speed` is 1 when absent. `subframe_update` (Effekseer
entries) is accepted and changes nothing here: the game's engine sets a flag of its own Effekseer build on such effects
and no reader of it is known.

The effects run on Caribbean Legend's clock (`EffectFrames`): 100 Effekseer frames a second of real time (a frame's
milliseconds, at most 100, times 0.1) times the game's time scale, at most 25 a frame, advanced in whole-frame steps.
The table's speeds are set for it: the chimney smoke's 0.6 plays at the editor's 60 frames a second.

`_smoke_lighting` is not an effect but a settings block: `night_ambient_scale` (clipped to 0..1) multiplies the fill
light of the effects in `files` at night (`effekseer::SetNightAmbient`, given when the entity starts).

The table is read on first use; anything else it holds, an unknown key included, is logged and left out
(`effect_table.hpp`).

## Natives

| Native | Behaviour |
| --- | --- |
| `int CheckAndCreateEffect(id, x, y, z, ax, ay, az, lifetime, isDirect)` | an Effekseer id plays at the position, turned by the angles, at the table's speed, and returns its handle (-1 when it cannot play); a particle system id goes to the `particles` entity (`PS_CREATE`, or `PS_CREATEX` with `isDirect`) with the lifetime, and returns -1; an id the table does not name creates nothing and returns -1 (logged once per id). `isDirect`: the angles are a direction (`storm::math::directionAngles`). An Effekseer effect takes no lifetime: the scripts end one through its dynamic input 3 (`SetEffectLifeTime`). |
| `int ReloadEffect(id)` | reads a loaded effect again, or loads it: 1 / 0 |
| `void ReloadAllEffects()` | reads every loaded effect of the table again |
| `int UnloadEffect(id)` | releases a loaded effect: 1, or 0 when it was not loaded |
| `void UnloadAllEffects()` | releases every effect |
| `void SetEffectPointLightGroup(handle, group)` | the effect follows a point light group (a light type such as `torchlight`): shown and running only in the hours the place's lighting preset lists for the group (`point_lights`, scene_data `PointLightGroupLit`; a group it does not list is always lit); an empty group unties it. A torch's flame goes out by day where its lights do. |

The engine plays the flames of the props a location places the same way (`storm/effects/lit_effects.hpp`, `PlayLitEffect`; location/src/prop_lights.hpp): the effect of its flame locators, tied to the prop's light type.

## Messages (`MSG_EFFECT_*`, the values of the game's `Resource/shared/messages.h`)

| Message | Format after the code | Result |
| --- | --- | --- |
| `PLAY` | `s` id, `fff` position, then optionally `fff` angles, `fff` scale, `l` start frame | handle or -1 |
| `PLAY_FILE` | `s` game path, then as `PLAY` | handle or -1 |
| `DELETE`, `STOP_ROOT`, `IS_PLAYING` | `l` handle | `IS_PLAYING`: 1 / 0 |
| `DELETE_ALL` | — | |
| `UPDATE_POS`, `ADD_SHIFT`, `UPDATE_ROT`, `SET_TARGET_POS`, `SET_SCALE` | `l` handle, `fff` | |
| `GET_POS` | `l` handle, `eee` float variables | |
| `SET_PARAMETER` / `GET_PARAMETER` | `l` handle, `l` dynamic input, `f` value / `e` float variable | |
| `SEND_TRIGGER` | `l` handle, `l` trigger | |
| `PAUSE` | `l` handle, `l` paused | |
| `PAUSE_ALL` | `l` paused | |
| `SET_SPEED` / `GET_SPEED` | `l` handle, `f` / `e` | |
| `SET_COLOR` | `l` handle, `l` ARGB | |
| `SET_CAPTURE` | `l` on | |
| `STOP_CAPTURED` | — | |

`SET_CAPTURE` and `STOP_CAPTURED` come from the `particles` entity, as in Caribbean Legend's engine: between
`PS_CREATIONCAPTURE_BEG` and `_END` (a location's effects: `Program/locations/particles.c` `CreateParticles`) the
effects played are noted, and `PS_CLEAR_CAPTURED` (the day turning to night or back, before the scripts make them
again) or the next capture's begin stops them. Without it every change of the day would add a second set of chimney
smoke over the first.

The scripts create the entity without layers: it adds itself to `EXECUTE` and `SEA_EXECUTE` (the update) and to
`REALIZE` at the particle systems' place (`PARTICLES_REALIZE_PRIORITY`, after every model: an interior's shell draws
at level 65538 and would cover a flame drawn before it) and to `SEA_REALIZE` at 65536, where the scripts put the
`particles` entity (the draw). The land and the sea pairs are never active together.
