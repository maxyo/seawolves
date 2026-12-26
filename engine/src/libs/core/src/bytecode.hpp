#pragma once

// The form the VM runs (core README "The interpreter"): a function's bytecode decoded once, at its first call. The
// bytecode itself (one byte of token type, the data size, the data; operands as tokens of their own) stays what the
// compiler writes, the script cache stores and an error's file and line are found in.

#include "token.h"

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

struct FuncInfo;

namespace storm::script
{
// Instructions the bytecode has no token for.
enum DecodedOnly : uint8_t
{
    kMalformed = TOKEN_TYPES_COUNT, // without the operands it takes, or a token that is no instruction
    kStop,                          // COMPILER::StopAtNextLine
    // Several instructions the compiler always writes in a row, done in one step (Decoder::Join). They leave what the
    // row leaves: the variables, the attributes, the errors and the values on the stack, those above its top included
    // (a variable declared without a value starts as what its place held).
    kPushElement,    // STACK_ALLOC; STACK_WRITE_BXINDEX x
    kPushReference,  // STACK_ALLOC; SETREF STACK_TOP x
    kWriteAttribute, // MOVEAP x (or MOVEAP_BXINDEX, `integer`); ADVANCE_AP name; STACK_WRITE AP_VALUE
    kPushAttribute,  // STACK_ALLOC; kWriteAttribute without an index
    kPushOptional,   // STACK_ALLOC; MOVEAP x (MOVEAP_QUIET: `integer`); ADVANCE_AP_QUIET name; STACK_POP_VOID; PUSH_AP
    kDefault,        // STACK_PUSH x; ATTR_DEFAULT (its type in operand2)
    kLoadIndex,      // STACK_PUSH x; STACK_POP BX
    kIncrement,      // VARIABLE x; OP_INC
    kDecrement,      // VARIABLE x; OP_DEC
    kCompare,        // STACK_PUSH x; OP_LESSER STACK_TOP y (ComparisonOf); STACK_POP EX; before a conditional jump
    kCompareKeep,    // the same with STACK_READ EX: the result stays on the stack
    kTest,           // STACK_POP EX; before a conditional jump
    kTestKeep,       // STACK_READ EX; before a conditional jump
    kAssign,         // VARIABLE x; STACK_PUSH y; MOVE; STACK_POP_VOID
    kMovePop,        // MOVE; STACK_POP_VOID
    kReturnValue,    // STACK_POP EX; FUNCTION_RETURN
    kCheckAttribute, // STACK_PUSH x (or kPushReference: SETREF in operand2); STACK_PUSH "name"; CALL_FUNCTION of
                     // the built-in CheckAttribute, a path of names; value2: the first one's place in `names`
    kDecodedEnd
};
static_assert(kDecodedEnd <= 256);

struct Instruction
{
    uint8_t code;      // S_TOKEN_TYPE or DecodedOnly
    uint8_t operand;   // S_TOKEN_TYPE of the first operand (END_OF_PROGRAMM: none) ...
    uint8_t operand2;  // ... and of the second
    bool statement;    // the first instruction of a source line
    uint32_t position; // where the bytecode after it (and its operands) starts: names its line in the source
    uint32_t value;    // the first operand's number: a variable, an attribute name, a function, a count, a text's size
    uint32_t value2;
    union {
        int64_t integer;    // NUMBER
        double number;      // FLOAT_NUMBER
        const char *text;   // STRING, a name, or the instruction's own data, in the segment's bytecode
        ptrdiff_t distance; // a jump: from this instruction to its target
    };
};
static_assert(sizeof(Instruction) == 24);

// The operator of kCompare and kCompareKeep, whose two operands may both need the whole instruction: the conditional
// jump after them holds it (its operand).
inline uint8_t ComparisonOf(const Instruction &compare)
{
    return (&compare + 1)->operand;
}

// A name the function looks up as text, one of a path's. Its code is found, and registered, by its first lookup (the
// order of the registrations is part of the saves).
struct Name
{
    std::string_view text; // in the segment's bytecode
    uint32_t code;
    bool last; // of its path
};

struct DecodedFunction
{
    struct Local
    {
        S_TOKEN_TYPE type;
        uint32_t elements;
        bool sized; // an array sized at run time, or of one element
    };
    std::vector<Instruction> code;   // ends with an instruction that does not go on to the next one
    std::vector<Local> locals;       // the variables after the arguments
    mutable std::vector<Name> names; // their codes stay as long as the segment does (COMPILER::Release drops both)
    // An `else` stands without an `if` (`if (x); { ... } else ...`, which the games' scripts have): it tests what the
    // statements before it left in the expression register, so nothing is joined here, nor in what this function calls.
    bool strayElse = false;
    mutable std::unique_ptr<DecodedFunction> separate; // this function without joined instructions, when one calls it
};

// The function at `offset` of a segment's bytecode. `variables`: how many globals are declared; `check_attribute`: the
// function code of that built-in. `join`: rows of instructions become one (DecodedOnly).
std::unique_ptr<DecodedFunction> Decode(const std::vector<char> &segment, uint32_t offset, const FuncInfo &function,
                                        size_t variables, uint32_t check_attribute, bool join);
} // namespace storm::script
