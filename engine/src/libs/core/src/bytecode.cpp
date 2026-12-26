#include "bytecode.hpp"

#include "s_functab.h"
#include "script_numbers.hpp"
#include "string_codec.h"

#include <algorithm>
#include <cstring>

namespace storm::script
{
namespace
{
struct Token
{
    S_TOKEN_TYPE type;
    const char *data;
    uint32_t size;
};

class Reader
{
  public:
    Reader(const std::vector<char> &segment, uint32_t position) : segment_(segment), position_(position)
    {
    }
    // The next token; END_OF_PROGRAMM where the bytecode ends or a token does not fit in it.
    Token Next()
    {
        const size_t left = segment_.size() - position_;
        const char *const at = segment_.data() + position_;
        size_t head = 2;
        uint32_t size = 0;
        if (left >= head)
        {
            size = static_cast<uint8_t>(at[1]);
            if (size == 0xff)
            {
                head += sizeof(uint32_t);
                if (left >= head)
                    std::memcpy(&size, at + 2, sizeof(uint32_t));
            }
        }
        if (left < head || left - head < size)
        {
            position_ = static_cast<uint32_t>(segment_.size());
            return {END_OF_PROGRAMM, nullptr, 0};
        }
        position_ += static_cast<uint32_t>(head + size);
        return {static_cast<S_TOKEN_TYPE>(static_cast<uint8_t>(at[0])), at + head, size};
    }
    [[nodiscard]] uint32_t Position() const
    {
        return position_;
    }

  private:
    const std::vector<char> &segment_;
    uint32_t position_;
};

template <typename T> T Number(const Token &token, size_t at = 0)
{
    T value{};
    if (token.size >= at + sizeof(T))
        std::memcpy(&value, token.data + at, sizeof(T));
    return value;
}

// Tokens the VM has nothing to do for: the source lines of the debug information, the end of a statement, and what the
// compiler leaves of the source text.
bool Nothing(S_TOKEN_TYPE type)
{
    switch (type)
    {
    case DEBUG_LINE_CODE:
    case DEBUG_FILE_NAME:
    case SEPARATOR:
    case GOTO_COMMAND:
    case CONTINUE_COMMAND:
    case BREAK_COMMAND:
    case UNKNOWN:
    case VAR_OBJECT:
    case VAR_STRING:
    case VAR_FLOAT:
    case VAR_INTEGER:
    case VAR_PTR:
    case OPEN_BRACKET:
    case CLOSE_BRACKET:
    case COMMA:
    case DOT:
    case NUMBER:
    case FLOAT_NUMBER:
    case STRING:
        return true;
    default:
        return false;
    }
}

bool IsJump(S_TOKEN_TYPE type)
{
    return type == JUMP || type == JUMP_Z || type == JUMP_NZ;
}

bool IsVariable(uint8_t operand)
{
    return operand == LOCAL_VARIABLE || operand == VARIABLE;
}

// A constant: it takes the instruction's union.
bool IsConstant(uint8_t operand)
{
    return operand == NUMBER || operand == FLOAT_NUMBER || operand == STRING;
}

bool IsComparison(uint8_t code)
{
    return code >= OP_BOOL_EQUAL && code <= OP_NOT_EQUAL;
}

bool IsBinary(uint8_t code)
{
    return IsComparison(code) || (code >= OP_MINUS && code <= OP_MODUL) || code == OP_BOOL_AND || code == OP_BOOL_OR ||
           code == OP_BIT_OR || code == OP_BIT_AND || code == OP_SHL || code == OP_SHR;
}

// The instructions go on from here only by a jump.
bool Ends(uint8_t code)
{
    return code == FUNCTION_RETURN || code == FUNCTION_RETURN_VOID || code == JUMP || code == kMalformed ||
           code == CASE_COMMAND;
}

class Decoder
{
  public:
    Decoder(const std::vector<char> &segment, uint32_t offset, const FuncInfo &function, size_t variables,
            uint32_t check_attribute)
        : segment_(segment), start_(offset), locals_(function.local_vars.size()), variables_(variables),
          check_attribute_(check_attribute)
    {
    }

    std::vector<Instruction> Run(bool join)
    {
        // Where the function ends: at the first return or jump no jump leads beyond.
        Reader reader(segment_, start_);
        uint32_t reached = start_;
        bool statement = false;
        for (;;)
        {
            const uint32_t at = reader.Position();
            const Token token = reader.Next();
            if (token.type == DEBUG_LINE_CODE)
                statement = true;
            if (Nothing(token.type))
                continue;
            starts_.push_back(at);
            Instruction instruction{};
            instruction.code = token.type;
            instruction.statement = statement;
            statement = false;
            if (!Operands(instruction, token, reader))
                instruction.code = kMalformed;
            instruction.position = reader.Position();
            if (IsJump(token.type) && instruction.value < segment_.size())
                reached = std::max(reached, instruction.value);
            code_.push_back(instruction);
            // a jump may lead to the tokens dropped after this instruction: the end is decided here, not after them
            if (Ends(instruction.code) && (reader.Position() > reached || reader.Position() >= segment_.size()))
                break;
        }
        stray_else_ = HasStrayElse();
        if (join && !stray_else_)
            Join();
        Jumps();
        return std::move(code_);
    }

    [[nodiscard]] bool StrayElse() const
    {
        return stray_else_;
    }

    [[nodiscard]] std::vector<Name> Names()
    {
        return std::move(names_);
    }

  private:
    // JUMP_NZ is an `||`, right after its left operand is read into the register, or an else. An else's if ends with
    // POP_EXPRESULT, the condition it kept on the stack; the only other way to it is the else before it in a chain.
    // `else { else ...` tests again what the first one tested.
    [[nodiscard]] bool HasStrayElse() const
    {
        std::vector<uint32_t> targets; // of the other jumps
        for (const Instruction &at : code_)
            if (at.code == JUMP || at.code == JUMP_Z)
                targets.push_back(at.value);
        std::ranges::sort(targets);
        for (size_t n = 0; n < code_.size(); n++)
        {
            if (code_[n].code != JUMP_NZ || (n != 0 && code_[n - 1].code == STACK_READ))
                continue;
            if (n == 0 || (code_[n - 1].code != POP_EXPRESULT && code_[n - 1].code != JUMP_NZ))
                return true;
            const auto target = std::ranges::upper_bound(targets, starts_[n - 1]);
            if (target != targets.end() && *target <= starts_[n])
                return true;
        }
        return false;
    }

    // Rows of instructions become one (DecodedOnly). A row is broken by a jump into its middle and by a new source line
    // (an error names its line).
    void Join()
    {
        std::vector<uint32_t> targets;
        for (const Instruction &at : code_)
            if (IsJump(static_cast<S_TOKEN_TYPE>(at.code)))
                targets.push_back(at.value);
        std::ranges::sort(targets);
        auto target = targets.begin();
        std::vector<Instruction> code;
        std::vector<uint32_t> starts;
        size_t row = 0; // how many instructions at the end of `code` nothing separates from the next one
        for (size_t n = 0; n < code_.size(); n++)
        {
            const bool entered = target != targets.end() && *target <= starts_[n];
            while (target != targets.end() && *target <= starts_[n])
                ++target;
            row = entered || code_[n].statement ? 1 : row + 1;
            code.push_back(code_[n]);
            starts.push_back(starts_[n]);
            const size_t joined = JoinLast(code, row);
            row -= joined;
            starts.resize(code.size());
        }
        code_ = std::move(code);
        starts_ = std::move(starts);
    }

    // Names with dots between them, none empty.
    static bool IsPath(std::string_view text)
    {
        return !text.empty() && text.front() != '.' && text.back() != '.' && text.find("..") == text.npos;
    }

    uint32_t AddPath(std::string_view text)
    {
        const auto first = static_cast<uint32_t>(names_.size());
        for (size_t dot = text.find('.'); dot != text.npos; dot = text.find('.'))
        {
            names_.push_back({text.substr(0, dot), STRING_CODEC::kInvalidCode, false});
            text.remove_prefix(dot + 1);
        }
        names_.push_back({text, STRING_CODEC::kInvalidCode, true});
        return first;
    }

    // Joins the last instruction to those before it, `row` of them at most (itself included); how many are gone.
    size_t JoinLast(std::vector<Instruction> &code, size_t row)
    {
        const size_t size = code.size();
        const auto before = [&](size_t n) -> const Instruction * { // the n-th before the last
            return n < row ? &code[size - 1 - n] : nullptr;
        };
        const auto is = [&](size_t n, uint8_t kind) { return before(n) && before(n)->code == kind; };
        const auto pushes = [&](size_t n) { // a constant or a variable
            return is(n, STACK_PUSH) && (IsConstant(before(n)->operand) || IsVariable(before(n)->operand));
        };
        const auto names = [&](size_t n) { return is(n, LOCAL_VARIABLE) || is(n, VARIABLE); };
        // `gone` instructions before the last one become `made`, with the last one's position and the first one's line
        const auto make = [&](size_t gone, uint8_t kind, Instruction made) {
            made.code = kind;
            made.position = code.back().position;
            made.statement = before(gone)->statement;
            code.resize(size - gone);
            code.back() = made;
            return gone;
        };
        const Instruction last = code.back();
        switch (last.code)
        {
        case STACK_WRITE: {
            if (last.operand != AP_VALUE)
                return is(1, STACK_ALLOC) ? make(1, STACK_PUSH, last) : 0;
            if (!is(1, ADVANCE_AP) || before(1)->operand != ACCESS_WORD_CODE ||
                !(is(2, MOVEAP) || is(2, MOVEAP_BXINDEX)))
                return 0;
            Instruction made = *before(2);
            made.value2 = before(1)->value;
            made.integer = is(2, MOVEAP_BXINDEX);
            return !made.integer && is(3, STACK_ALLOC) ? make(3, kPushAttribute, made) : make(2, kWriteAttribute, made);
        }
        case STACK_WRITE_BXINDEX:
            return is(1, STACK_ALLOC) && IsVariable(last.operand) ? make(1, kPushElement, last) : 0;
        case SETREF: {
            Instruction made = last;
            made.operand = last.operand2;
            made.value = last.value2;
            return is(1, STACK_ALLOC) && last.operand == STACK_TOP ? make(1, kPushReference, made) : 0;
        }
        case CALL_FUNCTION: {
            const Instruction *const name = before(1);
            if (last.value != check_attribute_ || last.value2 != 2 || !is(1, STACK_PUSH) || name->operand != STRING ||
                std::strlen(name->text) != name->value || !IsPath({name->text, name->value}) ||
                !((pushes(2) && IsVariable(before(2)->operand)) || is(2, kPushReference)))
                return 0;
            Instruction made = *name;
            made.operand = before(2)->operand;
            made.value = before(2)->value;
            made.operand2 = is(2, kPushReference) ? SETREF : STACK_PUSH;
            made.value2 = AddPath({name->text, name->value});
            return make(2, kCheckAttribute, made);
        }
        case PUSH_AP: {
            const bool quiet = is(3, MOVEAP_QUIET);
            if (!is(1, STACK_POP_VOID) || !is(2, ADVANCE_AP_QUIET) || before(2)->operand != ACCESS_WORD_CODE ||
                !(quiet || is(3, MOVEAP)) || !is(4, STACK_ALLOC))
                return 0;
            Instruction made = *before(3);
            made.value2 = before(2)->value;
            made.integer = quiet;
            return make(4, kPushOptional, made);
        }
        case ATTR_DEFAULT: {
            if (!pushes(1))
                return 0;
            Instruction made = *before(1);
            made.operand2 = static_cast<uint8_t>(last.value);
            return make(1, kDefault, made);
        }
        case POP_EXPRESULT: // as STACK_POP EX
            code.back().code = STACK_POP;
            code.back().operand = EX;
            return 0;
        case STACK_POP:
            return last.operand == BX && pushes(1) ? make(1, kLoadIndex, *before(1)) : 0;
        case OP_INC:
        case OP_DEC:
            return names(1) ? make(1, last.code == OP_INC ? kIncrement : kDecrement, *before(1)) : 0;
        case STACK_POP_VOID: {
            if (!is(1, MOVE))
                return 0;
            if (!pushes(2) || !names(3))
                return make(1, kMovePop, *before(1));
            Instruction made = *before(2);
            made.operand2 = made.operand;
            made.value2 = made.value;
            made.operand = before(3)->operand;
            made.value = before(3)->value;
            return make(3, kAssign, made);
        }
        case FUNCTION_RETURN:
            return is(1, STACK_POP) && before(1)->operand == EX ? make(1, kReturnValue, last) : 0;
        case JUMP_Z:
        case JUMP_NZ: {
            // the jump stays the next instruction
            const bool keep = is(1, STACK_READ);
            if (!(keep || is(1, STACK_POP)) || before(1)->operand != EX)
                return 0;
            code[size - 2].code = keep ? kTestKeep : kTest;
            if (!before(2) || !IsComparison(before(2)->code) || !pushes(3) || before(2)->operand != STACK_TOP)
                return 0;
            const Instruction &compare = *before(2);
            const Instruction &push = *before(3);
            const bool constant = IsConstant(compare.operand2);
            if (!(constant || IsVariable(compare.operand2)) || (constant && IsConstant(push.operand)))
                return 0;
            Instruction made = constant ? compare : push;
            made.operand = push.operand;
            made.value = push.value;
            made.operand2 = compare.operand2;
            made.value2 = compare.value2;
            made.code = keep ? kCompareKeep : kCompare;
            made.position = before(1)->position;
            made.statement = push.statement;
            code.back().operand = compare.code; // ComparisonOf
            code[size - 4] = made;
            code[size - 3] = code.back();
            code.resize(size - 2);
            return 2;
        }
        default: {
            if (!IsBinary(last.code) || last.operand != STACK_TOP || last.operand2 != AX || !is(1, STACK_POP) ||
                before(1)->operand != AX)
                return 0;
            // the value the row takes to its right operand through AX
            Instruction made = last;
            if (!pushes(2))
            {
                made.operand2 = STACK_POP;
                return make(1, last.code, made);
            }
            made = *before(2);
            made.operand2 = made.operand;
            made.value2 = made.value;
            made.operand = STACK_TOP;
            return make(2, last.code, made);
        }
        }
    }

    // A jump's target is the first instruction at or after its position in the bytecode.
    void Jumps()
    {
        for (size_t n = 0; n < code_.size(); n++)
        {
            Instruction &jump = code_[n];
            if (!IsJump(static_cast<S_TOKEN_TYPE>(jump.code)))
                continue;
            const auto target = std::ranges::lower_bound(starts_, jump.value);
            if (jump.value < start_ || target == starts_.end())
                jump.code = kMalformed;
            else
                jump.distance = target - starts_.begin() - static_cast<ptrdiff_t>(n);
        }
    }

    bool Variable(const Token &token) const
    {
        return token.type == LOCAL_VARIABLE ? Number<uint32_t>(token) < locals_
                                            : token.type == VARIABLE && Number<uint32_t>(token) < variables_;
    }

    static bool Register(const Token &token)
    {
        return token.type == STACK_TOP || token.type == AX || token.type == BX || token.type == EX;
    }

    // A value a constant, a register, a variable or rAP gives.
    bool Value(Instruction &into, const Token &token) const
    {
        into.operand = token.type;
        into.value = Number<uint32_t>(token);
        switch (token.type)
        {
        case NUMBER:
            into.integer = token.size == sizeof(int64_t) ? Number<int64_t>(token) : Number<int32_t>(token);
            return true;
        case FLOAT_NUMBER:
            into.number = token.size == sizeof(double) ? Number<double>(token) : fromNativeFloat(Number<float>(token));
            return true;
        case STRING: // its size with the terminator, then the text
            into.text = token.data + sizeof(uint32_t);
            into.value--;
            return token.size > sizeof(uint32_t);
        case AP_VALUE:
            return true;
        default:
            return Variable(token) || (Register(token) && token.type != STACK_TOP);
        }
    }

    // The variable or register an instruction works on: the first operand or the second.
    bool Place(Instruction &into, const Token &token, bool second = false) const
    {
        (second ? into.operand2 : into.operand) = token.type;
        (second ? into.value2 : into.value) = Number<uint32_t>(token);
        return Variable(token) || Register(token);
    }

    bool Arguments(Instruction &into, Reader &reader) const
    {
        const Token count = reader.Next();
        into.value2 = Number<uint32_t>(count);
        return count.type == ARGS_NUM;
    }

    bool Operands(Instruction &into, const Token &token, Reader &reader) const
    {
        into.value = Number<uint32_t>(token);
        into.text = token.data;
        switch (token.type)
        {
        case STACK_COMPARE:
        case POP_EXPRESULT:
        case PUSH_EXPRESULT:
        case POP_NZ:
        case POP_VOID:
        case STACK_ALLOC:
        case STACK_POP_VOID:
        case FUNCTION_RETURN:
        case FUNCTION_RETURN_VOID:
        case OP_INC:
        case OP_DEC:
        case OP_INCADD:
        case OP_DECADD:
        case OP_MULTIPLYEQ:
        case OP_DIVIDEEQ:
        case OP_OREQ:
        case OP_ANDEQ:
        case CASE_COMMAND:
        case JUMP:
        case JUMP_Z:
        case JUMP_NZ:
        case ACCESS_WORD_CODE:
        case ACCESS_WORD:
        case OP_CAST:
        case PUSH_NULL:
        case OP_IS_TYPE:
        case PUSH_AP:
        case ATTR_DEFAULT:
        case OP_IN:
        case ARRAY_BUILD:
        case ADVANCE_AP_EXPR:
        case ACCESS_EXPR:
        case NEW_ARRAY:
        case STACK_INDEX:
        case LEFTOP_SUBINDEX:
        case AP_FROM_STACK:
        case AP_CHILD:
        case ATTR_PARENT:
        case ATTR_DELETE:
        case OBJ_NEW:
        case OBJ_SET: // the key's size, then the key
            return true;
        case RANGE_NEXT: // four local variables, the last one optional
            return token.size == 4 * sizeof(uint32_t);
        case LOCAL_VARIABLE:
        case VARIABLE:
            into.operand = token.type;
            return Variable(token);
        case CALL_FUNCTION:
        case CALL_METHOD: // the name's size, then the name
        case CALL_NAMED:
            return Arguments(into, reader);
        case CALL:
            return Place(into, reader.Next()) && Arguments(into, reader);
        case PUSH_OBJID:
        case PUSH_OBJID_BXINDEX:
        case ACCESS_VAR: {
            const Token variable = reader.Next();
            return Place(into, variable) && Variable(variable);
        }
        case SETAREF:
            return reader.Next().type == STACK_TOP && reader.Next().type == AP;
        case SETREF:
        case SETREF_BXINDEX: {
            const Token destination = reader.Next();
            const Token source = reader.Next();
            return Place(into, destination) && (Variable(destination) || destination.type == STACK_TOP) &&
                   Place(into, source, true) && Variable(source);
        }
        case MOVE:
        case MOVE_HOLD:
            return reader.Next().type == LEFT_OPERAND && reader.Next().type == STACK_TOP;
        case STACK_PUSH:
        case STACK_WRITE:
        case STACK_WRITE_BXINDEX:
            return Value(into, reader.Next());
        case STACK_POP:
        case STACK_READ: {
            const Token to = reader.Next();
            return Place(into, to) ? to.type != STACK_TOP : to.type == LEFTOP_INDEX;
        }
        case OP_SLICE: { // flags; the text
            const Token text = reader.Next();
            return Place(into, text, true);
        }
        case OP_BIT_NOT:
        case OP_IS_NULL:
        case OP_TYPEID:
        case OP_SIZEOF_REF:
        case RESIZE_ARRAY:
        case SET_ARRAY_SIZE:
        case OP_BOOL_CONVERT:
        case OP_SMINUS:
        case OP_BOOL_NEG:
            return Place(into, reader.Next());
        case OP_BIT_OR:
        case OP_BIT_AND:
        case OP_SHL:
        case OP_SHR:
        case OP_BOOL_AND:
        case OP_BOOL_OR:
        case OP_NOT_EQUAL:
        case OP_LESSER_OR_EQUAL:
        case OP_LESSER:
        case OP_GREATER_OR_EQUAL:
        case OP_GREATER:
        case OP_BOOL_EQUAL:
        case OP_PLUS:
        case OP_MINUS:
        case OP_MULTIPLY:
        case OP_DIVIDE:
        case OP_MODUL:
        case OP_POWER: {
            const Token left = reader.Next();
            const Token right = reader.Next();
            return Place(into, left) && Place(into, right, true);
        }
        case MOVEAP:
        case MOVEAP_QUIET:
        case MOVEAP_BXINDEX:
            return reader.Next().type == AP && Place(into, reader.Next());
        case ADVANCE_AP:
        case ADVANCE_AP_QUIET:
        case VERIFY_AP: {
            const Token name = reader.Next();
            Place(into, name);
            return name.type == ACCESS_WORD_CODE || Variable(name);
        }
        default:
            return false;
        }
    }

    const std::vector<char> &segment_;
    const uint32_t start_;
    const size_t locals_;
    const size_t variables_;
    const uint32_t check_attribute_;
    std::vector<Name> names_;
    std::vector<Instruction> code_;
    std::vector<uint32_t> starts_; // of the instructions in the bytecode
    bool stray_else_ = false;
};
} // namespace

std::unique_ptr<DecodedFunction> Decode(const std::vector<char> &segment, uint32_t offset, const FuncInfo &function,
                                        size_t variables, uint32_t check_attribute, bool join)
{
    auto decoded = std::make_unique<DecodedFunction>();
    Decoder decoder(segment, offset, function, variables, check_attribute);
    decoded->code = decoder.Run(join);
    decoded->strayElse = decoder.StrayElse();
    decoded->names = decoder.Names();
    for (size_t n = function.arguments; n < function.local_vars.size(); n++)
    {
        const LocalVarInfo &local = function.local_vars[n];
        const auto elements = static_cast<uint32_t>(local.elements);
        decoded->locals.push_back({local.type, elements, elements == 0 || (local.array && elements == 1)});
    }
    return decoded;
}
} // namespace storm::script
