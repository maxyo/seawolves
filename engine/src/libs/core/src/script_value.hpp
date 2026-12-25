#pragma once

// Numbers and texts read where they lie, a script variable or the bytecode, without a copy through the stack and the
// registers: what the VM's joined instructions (bytecode.hpp) compute with. The rules are DATA's own (README "Script
// arithmetic"), for the pairs of operands that report nothing; a STORM_VM_VERIFY build compares every result with
// DATA's.

#include "script_arithmetic.hpp"
#include "script_numbers.hpp"
#include "string_compare.hpp"
#include "token.h"

#include <cstdint>
#include <string_view>

namespace storm::script
{
struct Value
{
    // VAR_INTEGER, VAR_FLOAT or VAR_STRING; UNKNOWN: anything else, a NaN too (each copy of one is reported)
    S_TOKEN_TYPE type = UNKNOWN;
    bool referenced = false; // a reference to a variable led to it
    union {
        int64_t integer = 0;
        double number;
    };
    std::string_view text;

    static Value Integer(int64_t integer)
    {
        Value value;
        value.type = VAR_INTEGER;
        value.integer = integer;
        return value;
    }
    static Value Number(double number)
    {
        Value value;
        value.type = number == number ? VAR_FLOAT : UNKNOWN;
        value.number = number;
        return value;
    }
    static Value Text(std::string_view text)
    {
        Value value;
        value.type = VAR_STRING;
        value.text = text;
        return value;
    }
    [[nodiscard]] bool IsNumber() const
    {
        return type == VAR_INTEGER || type == VAR_FLOAT;
    }
    // for an operation with a float on the other side
    [[nodiscard]] double AsFloat() const
    {
        return type == VAR_INTEGER ? Numbers::toFloat(integer) : number;
    }
    // an operand of && and ||
    [[nodiscard]] bool AsBool() const
    {
        return type == VAR_INTEGER ? integer != 0 : Numbers::boolOperand(number);
    }
};

template <class T> bool Ordered(uint8_t comparison, const T &left, const T &right)
{
    switch (comparison)
    {
    case OP_BOOL_EQUAL:
        return left == right;
    case OP_NOT_EQUAL:
        return left != right;
    case OP_GREATER:
        return left > right;
    case OP_GREATER_OR_EQUAL:
        return left >= right;
    case OP_LESSER:
        return left < right;
    default: // OP_LESSER_OR_EQUAL
        return left <= right;
    }
}

inline bool OrderedText(uint8_t comparison, std::string_view left, std::string_view right)
{
    switch (comparison)
    {
    case OP_BOOL_EQUAL:
        return iEquals(left, right);
    case OP_NOT_EQUAL:
        return !iEquals(left, right);
    case OP_GREATER:
        return iGreater(left, right);
    case OP_GREATER_OR_EQUAL:
        return iGreaterOrEqual(left, right);
    case OP_LESSER:
        return iLess(left, right);
    default: // OP_LESSER_OR_EQUAL
        return iLessOrEqual(left, right);
    }
}

// left == != > >= < <= && || right; false: the pair has a rule of its own (a text with a number, an attribute).
inline bool Compare(uint8_t operation, const Value &left, const Value &right, bool &result)
{
    if (left.IsNumber() && right.IsNumber())
    {
        if (operation == OP_BOOL_AND)
            result = left.AsBool() && right.AsBool();
        else if (operation == OP_BOOL_OR)
            result = left.AsBool() || right.AsBool();
        else if (left.type == VAR_INTEGER && right.type == VAR_INTEGER)
            result = Ordered(operation, left.integer, right.integer);
        else
            result = Ordered(operation, left.AsFloat(), right.AsFloat());
        return true;
    }
    if (left.type != VAR_STRING || right.type != VAR_STRING || operation == OP_BOOL_AND || operation == OP_BOOL_OR)
        return false;
    result = OrderedText(operation, left.text, right.text);
    return true;
}

// int(x), float(x) and string(x); false: a conversion that writes a text, or gives a NaN (reported when it is copied).
inline bool Cast(const Value &from, S_TOKEN_TYPE to, Value &result)
{
    if (from.type == UNKNOWN)
        return false;
    if (to == VAR_INTEGER)
        result = Value::Integer(from.type == VAR_STRING  ? Numbers::parseInt(from.text)
                                : from.type == VAR_FLOAT ? Numbers::toInt(from.number)
                                                         : from.integer);
    else if (to == VAR_FLOAT)
        result = Value::Number(from.type == VAR_STRING ? Numbers::parseFloat(from.text) : from.AsFloat());
    else if (to == VAR_STRING && from.type == VAR_STRING)
        result = Value::Text(from.text);
    else
        return false;
    return result.type != UNKNOWN;
}

// left + - * / right of two numbers; false: other operands, or a division by zero.
inline bool Calculate(Arithmetic operation, const Value &left, const Value &right, Value &result)
{
    if (!left.IsNumber() || !right.IsNumber())
        return false;
    if (left.type == VAR_INTEGER && right.type == VAR_INTEGER)
    {
        result.type = VAR_INTEGER;
        switch (operation)
        {
        case Arithmetic::Add:
            result.integer = Numbers::addInt(left.integer, right.integer);
            return true;
        case Arithmetic::Subtract:
            result.integer = Numbers::subInt(left.integer, right.integer);
            return true;
        case Arithmetic::Multiply:
            result.integer = Numbers::mulInt(left.integer, right.integer);
            return true;
        case Arithmetic::Divide:
            if (right.integer == 0)
                return false;
            result.integer = Numbers::divInt(left.integer, right.integer);
            return true;
        }
        return false;
    }
    result.type = VAR_FLOAT;
    switch (operation)
    {
    case Arithmetic::Add:
        result.number = Numbers::addFloat(left.AsFloat(), right.AsFloat());
        return true;
    case Arithmetic::Subtract:
        result.number = Numbers::subFloat(left.AsFloat(), right.AsFloat());
        return true;
    case Arithmetic::Multiply:
        result.number = Numbers::mulFloat(left.AsFloat(), right.AsFloat());
        return true;
    case Arithmetic::Divide:
        if (right.type == VAR_INTEGER ? right.integer == 0 : Numbers::zeroDivisor(right.number))
            return false;
        result.number = Numbers::divFloat(left.AsFloat(), right.AsFloat());
        return true;
    }
    return false;
}
} // namespace storm::script
