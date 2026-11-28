# core

The engine core: entities and services, the script compiler and VM, attributes, saves.

## Script numbers

A script value (`DATA`) keeps an int in an `int64_t` and a float in a `double` for every game. Every game computes
them in the narrow model (`storm::script::Numbers`, `src/script_numbers.hpp`): 32-bit ints that wrap and float32
floats rounded at every operation, the operations of the VM before its slots were widened, on the narrowed operands.
The slots never hold a value outside int32 or float32.

`DATA`'s operators and conversions go through `Numbers`: arithmetic, an int compared with a float, int ↔ float,
`string(x)`, `"text" + x`, text → number. Narrow by their own code, not through `Numbers`: float → attribute text
(`%.7f`, `number_text.hpp`; `%g` in `attributes.cpp`), `GetInt()`/`GetFloat()` of a string (`strtoll`, `atof`), the
internal functions (`internal_functions.cpp`), the VM's own reads of a register (`compiler.cpp`: conditions, array
indices and sizes), event and message arguments, and the save writer (`save_state.hpp`, 4-byte values): all read
through `Get(int32_t&)` / `Get(float&)`.

The boundary: natives and entity code see 32-bit values. `VDATA`'s `Get(int32_t&)`, `Get(float&)`, `GetInt()`,
`GetFloat()` narrow the slot (`toNativeInt`: the low 32 bits; `toNativeFloat`: rounded to float32), and
`Set(int32_t)` / `Set(float)` widen. A NaN crosses by its bits, so a signalling NaN from a native or a save keeps
them. Of two NaNs meeting in `+` or `*` the left one is the result, on every platform. Bytecode literals are 4 bytes.
