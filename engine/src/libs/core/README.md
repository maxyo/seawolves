# core

The engine core: entities and services, the script compiler and VM, attributes, saves.

## The interpreter

The compiler writes a segment's **bytecode**: a byte of token type, the size of the data, the data; an instruction's
operands are tokens of their own. The script cache stores it, and an error finds its file and line in it. The VM does
not run it: at a function's first call `storm::script::Decode` (`src/bytecode.hpp`) turns it into a row of fixed-size
`Instruction`s, once, for as long as the segment is loaded (`SEGMENT_DESC::decoded`, `FuncInfo::decoded`). The decoder

- drops what the VM does nothing for (source lines, separators); the first instruction of a source line is marked;
- checks the operands, the variable codes and the jumps, so that running them does not: what does not fit becomes
  `kMalformed`, an error when it is reached;
- **joins** rows the compiler always writes together into one instruction (`DecodedOnly`, `Decoder::JoinLast`): two
  pushes, a comparison and the test of its result become `kCompare`, `x = y;` becomes `kAssign`. A row never spans a source line or a
  jump's target.

`COMPILER::BC_Execute` (`src/execute.cpp`) runs them. A joined instruction reads its numbers and texts where they lie
(`script_value.hpp`: `Value`, `Compare`, `Calculate`; `DATA::Plain`, `DATA::Assign`) and does its row the plain way,
through the stack and the registers, for everything else: another type, a NaN, an array, a slot that still owns
something, anything that has an error to report. So the errors, their texts and lines are the plain ones. It also
leaves the numbers its pushes would have left above the stack's top, because a script sees them: `int i;` without a
value starts with whatever its place on the stack held. A `STORM_VM_VERIFY` build compares every such result with
`DATA`'s own operation, and every call's decoded function with its bytecode (`tools/vm_verify/README.md`).

An `else` can stand without an `if`: `if (x); { ... } else ...`, a semicolon too many, compiles, and both games ship such
lines. The `else` then tests what the last statement before it left in the expression register, a joined instruction's
leftovers included. A function with one (`DecodedFunction::strayElse`) runs without joined instructions, and so does
everything it calls (`COMPILER::keepsRegister_`).

An instruction's `position` is where the bytecode after it starts: `RunningPosition()` gives it to the error reports.
The limit of one engine call (`scriptCallLimit_`) counts decoded instructions, a straight run at a time.

## Script numbers

A script value (`DATA`) keeps an int in an `int64_t` and a float in a `double` for every game. How they are computed
is the game profile's `number_model` (`game_profile.hpp`), selected when the profile is chosen (`game_profile.cpp`)
into `storm::script::Numbers` (`src/script_numbers.hpp`):

- **Narrow** (To Each His Own): 32-bit ints that wrap and float32 floats rounded at every operation, the VM's
  arithmetic before the slots were widened. The slots never hold a value outside int32 or float32. Bytecode literals
  are 4 bytes. Of two NaNs meeting in `+` or `*` the left one is the result, on every platform.
- **Wide** (Caribbean Legend, as its own engine computes): 64-bit ints and doubles; literals of 8 bytes; number to
  text is the shortest fixed decimal of the double (also in attribute text), NaN spelled as MSVC does; text to number
  is a prefix parse (`from_chars`, fast_float), and a text compared with a number is read as a double (blanks and a
  `+` skipped) and compared as doubles; a NaN compares equal to anything and is a "Divide by zero" divisor; a
  float in a condition, `&&`, `||` and `bool()` is true when it is nonzero and not NaN, and `!` of a float is 1 only
  for 0 or NaN; an int to a negative power divides 1 by the base |n| - 1 times; a decimal literal is read as the
  uint64 bits (0 beyond 2^64 - 1);
  `shl`, `shr`, `and`, `or`, `argb` and `abs`, `sqr` work on 64 bits; the operators `|`, `&`, `<<`, `>>`, `~`,
  `|=`, `&=` too, on ints only (another operand is an error that keeps the left value), `>>` filling with zeros and
  a count of 64 or more (or negative) giving 0, as the narrow model does at 32; `sqrt`, `sin`, `cos`, `tan`, `atan`,
  `atan2`, `asin`, `acos` read an int64 or a double and give a double (`sqrt` of an int an int; of a NaN an error);
  `Pow` is `pow` of the doubles rounded to float32.

Both models: an int divided by -1 wraps; an int modulo a float floors the divisor, and a floor of 0 is "Divide by
zero"; a float to int conversion of NaN or an out-of-range value is the lowest int in the wide model (explicitly,
arm64 would saturate) and the platform's in the narrow one.

`DATA`'s operators and conversions, literals and defines, conditions, array indices and sizes, attribute text and the
internal functions above go through `Numbers`. The boundary: natives and entity code see 32-bit values through
`VDATA`'s `Get(int32_t&)`, `Get(float&)`, `GetInt()`, `GetFloat()` (`toNativeInt`: the low 32 bits; `toNativeFloat`:
rounded to float32; a NaN by its bits), and `Set(int32_t)` / `Set(float)` widen; the VM's own readers use
`Get(int64_t&)` / `Get(double&)`. Engine code writes a signed int into an attribute with
`ATTRIBUTES::SetAttributeUseInt` (the wide model's text is the signed number; the narrow one keeps the unsigned
32-bit text `SetAttributeUseDword` writes, which is for bit patterns). A message to an entity carries 32-bit values;
the arguments of `Event` and `PostEvent` keep the model's width (`MESSAGE::ScriptLong`, `ScriptFloat`). A save
(`save_state.hpp`) holds int and
float values in the width of the model: 4 bytes under the narrow one, 8 under the wide one, whose state is marked at
its start (until Caribbean Legend's saves are written in its own engine's format); a state of the other model is
refused.

## Script arithmetic

`+ - * /` and `+= -= *= /=` go through one dispatch, `DATA::Arithmetic`: the operands' kinds (int, float, text,
attribute reference, pointer, other) pick a rule from the model's table in `script_arithmetic.hpp` (`NarrowArithmetic`,
`WideArithmetic`); a refused pair is a script error that leaves the left value.

- Both models: numbers with numbers (an int beside a float becomes a float); `+` with text on either side
  concatenates (a number on the left becomes text); text + int, float, text, attribute or pointer appends its text.
  Anything else with text, objects, functions and unset references is refused.
- Wide only, as Caribbean Legend: an attribute operand stands for its value. One holding a value (`:=`)
  computes with it; in `a.b op= x` (and `r op= x` with `r` an aref) the result is held again, while an aref in an
  expression gives the result and leaves the attribute as it was (Caribbean Legend would change it). One holding text:
  `+` appends that text (a number on the left becomes text; an attribute without text adds nothing) and `- * /`
  refuse it; `a.b += x` appends to its text. An attribute on the left of `+` in an expression is its text. `x op= y`
  converts the result back to the variable's type (`int i; i -= 0.5;` truncates, `i += "3"` reads the text back as
  an int). `-` of an attribute reference negates its held value and refuses text.
- Narrow: attribute references take part only after text in `+` (an attribute as the target of `op=` is refused);
  `x op= y` leaves the variable with the result's type.
- Both models: a `ref` to a number assigned to an attribute gives the attribute the number's text (a float by the
  attribute rule) and leaves the variable as it was. This deliberately differs from the original engine, which
  converted the referenced variable itself to text (`count + 1` then gave "71"); no script of To Each His Own 1.7.3
  does it (static scan of its 930 scripts).

## Comparing objects

- Wide, as Caribbean Legend: `==` and `!=` between objects, `ref`s to objects and `aref`s ask whether both name the same
  object or attribute (`DATA::SameObject`), whatever they contain; two empty references are equal. An object itself is
  compared on the right, and on the left where the comparison is the condition of a jump; an expression copies it
  elsewhere, and comparing the copy is an error.
- Narrow: such a comparison is false both for `==` and for `!=`, and as a whole condition an error for objects. To Each
  His Own has one (an actor with a musket, LAi_actor.c) and runs as it did.
- Both models: `a.x == b.x` compares the texts or held values the attributes have. An `aref` beside a text or a number
  (`leaf == "x"`) is false in both; Caribbean Legend's engine would compare the attribute's text.

## Arrays

An array's elements live in a `std::deque` behind a pointer (`DATA::ArrayPTR`, `ArrayElements`): growing it (`+=`, `SetArraySize`, `@a = n`) never
moves an element, so a `ref` to one stays valid. Not covered: shrinking destroys the elements past the new size, and a
`ref` to one of them dangles (Caribbean Legend keeps each element alive behind a shared pointer).

## Attribute values and saved events

The game profile's `state_model` says what the script state holds besides variables and text attributes:

- **Storm** (To Each His Own): an attribute holds a text; `:=` is `=`; event handlers and posted events are not part
  of a save (the scripts set their handlers again when a save loads).
- **HighSeas** (Caribbean Legend, as its own engine): `obj.attr := value` (opcode `MOVE_HOLD`) makes the attribute
  hold a copy of the value (`ATTRIBUTES::Hold`): an int, a float, a text, a function reference, or a `ref` / `aref`
  (an object or an array is refused; a `ref` to one is held as that reference). Reading the attribute gives the value
  itself, `obj.attr$int(d)` and an aref's conversions convert it without a text between; its text (what engine code,
  `GetAttributeValue` and dumps read) is the value's text by the number model (a function: its name; a reference:
  none). Any text written to the attribute (`=`, engine setters) drops the held value; deleting the attribute drops
  it; copying the tree (`CopyAttributes`, `obj = other`) copies it. Our VM has no uint or bool type: such a value is
  an int. A dynamic object's actor (`ATTRIBUTES::SetReference`) is a held `ref` under both models. A held value is a
  value of the VM and reports through the compiler like a variable: `Hold` refuses a value without one, and a load
  gives every held value it reads the program's compiler (a held NaN loads as a NaN variable does, bits and report).
- HighSeas also: a save keeps the handlers set at run time and the posted events with their time left and their
  arguments (`script_events.hpp`; COMPILER `CaptureEvents` / `RestoreEvents`, the interim format's events section in
  `save_state.hpp`). An argument naming an attribute or a variable is saved by the global it belongs to, by name; an
  attribute of no global object as a copy; a variable or entity of no global is reported and saved empty; at the load
  an argument that no longer resolves drops its event, and a handler whose function the program does not have is not
  set, each with a warning (as the game's own loader does). An entity argument (`i`) comes back as its
  object, whose entity is read when the event runs (the load comes before the game's OnLoad makes the entities again;
  the game's own loader keeps the object too); an object without an entity then is reported. Nothing of a segment
  the engine attaches for itself (`COMPILER::Attach`: the touch interface's scripts, the scene sweep's) is saved:
  neither its variables nor its handlers nor the events its code posts; the engine attaches it again after a load.
  `PostEventNoTimeScale` scales its delay when posted, so a saved event's time is in the scaled clock; the event is
  saved marked as one, as the game's own engine marks it. A save of an earlier test build (format 1) has no events:
  its load says so once.

## Preloading

What the game would first read or build in the middle of play, a cannon's sound or the smoke of its shot, is prepared
while a place loads (`preload.hpp`). There is one list for every kind of resource; a kind is a `Provider` its library
registers: sounds (`sound_service`, on the mixer's worker, behind everything that is to be heard now), Effekseer effects
(`effects`), textures and material maps (`renderer`); all but the sounds on the game thread, a few milliseconds of each
frame of the loading screen, which stays until they are done. A new kind is a provider, a value of `Kind`, and `Used` /
`Read` where the game takes the resource.

- **A place is a path**: `mainmenu`, `worldmap`, `sea`, `land/<the location's type>/<its id>`. What a place used counts
  for it, for each part of its path, and for every place at once: so a tavern never visited gets what taverns use, and
  what every place uses is always prepared.
- **The list learns** (`src/preload_list.hpp`): a resource whose reading in the middle of play took a millisecond or more
  is added with its size and time; from then on each visit that uses it counts. Kept in `<cache root>/Preload/list.json`
  (the cache root is of one build of one game), written whole and off the game thread at each new place, once a minute and
  at the end; a damaged list or another game's starts anew with a warning. Counts are halved after 16 visits, so what is
  not used any more goes.
- **The game profile's rules** (`GameProfileFacts::preload_rules`) serve the first visits: how the ids of the sounds and
  effects of a fight begin, at sea and on land. A rule weighs as one visit, so the player's own soon decide.
- **The budget** (40 MB) is common: first what saves the most reading in the middle of play for its bytes, that is the
  often used, the slow to read and the small; a sound's reading weighs a quarter, it delays only the sound. What it has no room for is counted in the place's
  `Preload:` line. Music, speech and sounds long enough to be streamed are not on the list.
- **Another place** drops what is still queued; **low memory** also releases what was prepared and is not used, first.
- **The report**: once a minute, and at each new place, one line says what was read in the middle of play after all
  (`fact.read_in_play`: number, time, the longest by name).
