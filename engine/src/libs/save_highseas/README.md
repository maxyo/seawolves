# save_highseas

Reads the save files Caribbean Legend's own engine writes into typed values (`include/storm/save_highseas/save_file.hpp`):
`parse` takes a whole file image, `parseDescription` only the description and picture a save list shows, `parseState`
the state the engine's own save container (core `save_file.hpp`, which unpacks zlib and zstd alike) has unpacked.
Nothing here touches the script VM; the values keep their full width (64-bit integers, doubles).

A save is untrusted input and this is where its state enters: anything the reader does not know is refused (`Error`: the
part of the file, a typed `Problem`, the byte offset and a text quoting at most 64 bytes of the file), never skipped
or defaulted. Every byte of an accepted file is accounted for. A count is checked against the bytes left, and the
memory its values take is charged to a budget of 5 bytes per byte of the unpacked state (the game's saves take 3.7
and 3.9). Values and attributes nest at most 64 deep (the game's saves: 9).

## The file

| offset | field |
| --- | --- |
| 0 | info string, 32 bytes zero padded (the game does not read it; old builds leave garbage after the zero) |
| 32 | u32 extOffset (= 48 + packedSize), u32 extSize (the unpacked description) |
| 40 | u32 rawSize (the unpacked state, at most 0x8000000), u32 packedSize, the packed state |
| extOffset | u32 packed size, the packed description, then the end of the file |

Each part is one zstd frame or one zlib stream (newer builds of the game write zstd, older ones zlib). The container
is core's (`src/libs/core/src/save_file.hpp`, the one production unpacks every save with): a part decodes to at most
its declared size (up to 128 MiB) and keeps the size it decodes to, as the game does; a description is required.
Whatever it refuses is `Problem::Container`.

The description: u32 text bytes, u32 picture bytes, the text (`key=value` lines ending in `\r`, then one zero), the
picture: a JPEG, raw 960x540 pixels (blue, green, red, alpha), or none. A picture of 256x256 RGBA's size, whatever its bytes, marks the game's
oldest saves, whose array counts are read differently: refused.

## The state

`vdword`: one byte below 0xfe, `fe` + u16, or `ff` + u32. String: vdword length with the terminating zero, the bytes
(length 0 = null string; no zero inside).

    program directory, vdword n + n names (the attribute name table), vdword n + n segments, vdword n + n variables
    variable   name, value
    value      u32 type | flags << 16, i32 count (0: one value; -(n+1): an array of n), the elements (no header each)

| type | element |
| --- | --- |
| 6 int, 12 uint | 8 bytes |
| 7 float | an 8-byte double |
| 0xa9 bool | 8 bytes, 0 or 1 |
| 8 string, 0xd1 fref | string (fref: a function's name) |
| 9 object | u64 entity id of the saving process, the root attribute |
| 10 ref, 11 aref | vdword marker: `0xffffffff` empty; `0xffffffaa` vdword element (`0xffffffff` = whole), the global's name; `0xffffffbb` a value with its header written here; `0xffffffcc` vdword wild id. An aref adds its attribute path (a string) after any marker but the empty one |

Flags (OR-ed into a header's elements and attribute tree): 0x2 numbers are 8 bytes and attribute nodes have `holds`
(always set for int, float, bool, object); 0x4 wild; 0x8 attribute name codes are codes of the saved name table
(always set); 0x10 attribute nodes carry an observer list.

Attribute node: vdword children, vdword name code, vdword holds; holds 0: its text (a string); holds 1: `0xbb` + a
value, or `0xcc` + wild id; under 0x10 a vdword observer count (and as many function names); then the children.
A name code is `hash << 16 | position`: the hash is the ELF hash of the ASCII-lowered name, the position the number
of names before it in the table whose hashes share the low 16 bits. The first name of the table is the empty one
(code 0).

Wild ids number the values written inside references and attributes (`0xbb`), in file order: such a value takes
the next id, and when it is an array each of its elements then takes one before it is read. A `0xcc` names one
already written.

The global `__eventsData` holds the event system as attributes, read into `Events`: `eventTable.<event>.common.
<function> = flags` and an empty `object`; `postEventTable.<n>` with `nPeriod` (milliseconds left), `pEventName`,
`bNoTimeScale` (newer files) and an optional `pEventMsg` (`format`, `isThisObject`, `params.<n>`). A parameter has
the shape of its format letter, and any other shape is refused:

| letter | children of `params.<n>` |
| --- | --- |
| b w l f p s | `value`: the value as text |
| c | `x`, `y`, `z` |
| a, i (the entity's root attribute) | the global object the attribute belongs to: `varName`, `indexes.<n>` (decimal) when the global is an array, and for a only `attributes.<n>`, the names of the steps below the object's root; or, when no global owns it, `value`: a copy of the attribute (its text or held value, its children) |
| e | `objectId` and the object's attribute as for a |

## The sea

A game saved at sea keeps its ships, cannons, balls in the air and cameras as a hex text in `oSeaSave.save`, which the
sea's native modules write and read (this engine's: core `save_load.h`). `convertSeaState` (`sea_state.hpp`) turns the
game's layout into this engine's: an eight-digit byte count and the bytes, before them `ffffffff` and a four-digit version (none:
0; the newest known: 6). The layouts part in:

- a ball ends with the board it was fired from;
- a board of cannons: its fire zone is the ship type's, before the narrowing this engine saves it with; a first word
  of -1 announces a second one and, when that is not 0, two more fields per board; versions 2 and 5 add one word and
  four;
- the player's aim: from version 4 the game keeps its whole aim, this engine its target only, which starts anew;
- the fire camera, of which this engine keeps nothing: a save made in the aiming view (the player's aim says so) goes on
  in it, looking along the board the scripts name;
- the goods afloat after the forts, which this engine does not save.

The forts come last with one cannon per locator of the loaded model, uncounted: they pass unread.

## What the reader refuses that the game knows

- Written by the current writer only for what the game's scripts never do (natives and features mods could use):
  kstring values (0xc4), flag 0x1 (a variable made through the Lua binding), non-empty observer lists, event handlers
  of objects, an event's `format`.
- Old forms the current writer never emits: headers without 0x2 or 0x8, positive counts, references by variable
  index, the 256x256 picture.

Checks: `tests/save_highseas` (the reader and the sea on fixtures its own writer makes; a fuzz run; `save_highseas.corpus` dumps
the game's own saves from `$STORM_HIGHSEAS_SAVES` with counts and digests to compare two engines' files).
