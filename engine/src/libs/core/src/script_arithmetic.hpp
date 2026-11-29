#pragma once

namespace storm::script
{
// + - * / between two script values: which rule each pair of operand kinds follows (README "Script arithmetic").
enum class Arithmetic
{
    Add,
    Subtract,
    Multiply,
    Divide
};
enum class Operand
{
    Int,
    Float,
    Text,
    Attribute, // an attribute reference
    Pointer,
    Other // object, function reference, an unset reference
};
enum class ArithmeticRule
{
    Ints,        // int op int
    Floats,      // a float on either side, the int one converted
    Concatenate, // the left becomes text and the right's text is appended
    Attribute,   // the value of an attribute operand (text: appended by +, refused by - * /)
    Refused      // reported, the left value kept
};

// The VM's rules before the wide model, kept for the narrow one: numbers with numbers, and + with text.
constexpr ArithmeticRule NarrowArithmetic(Arithmetic operation, Operand left, Operand right)
{
    const bool number_left = left == Operand::Int || left == Operand::Float;
    const bool number_right = right == Operand::Int || right == Operand::Float;
    if (number_left && number_right)
        return left == Operand::Int && right == Operand::Int ? ArithmeticRule::Ints : ArithmeticRule::Floats;
    if (operation != Arithmetic::Add)
        return ArithmeticRule::Refused;
    if (number_left && right == Operand::Text)
        return ArithmeticRule::Concatenate;
    if (left == Operand::Text && right != Operand::Other)
        return ArithmeticRule::Concatenate;
    return ArithmeticRule::Refused;
}

// Caribbean Legend's own engine: an attribute operand stands for its value; in an expression an attribute on the
// left of + is its text (in `a.b += x` the attribute itself is the left operand).
constexpr ArithmeticRule WideArithmetic(Arithmetic operation, Operand left, Operand right, bool compound)
{
    if (left == Operand::Attribute && operation == Arithmetic::Add && !compound)
        left = Operand::Text;
    if (left == Operand::Attribute || right == Operand::Attribute)
    {
        const bool other =
            left == Operand::Other || left == Operand::Pointer || right == Operand::Other || right == Operand::Pointer;
        return other || (left == Operand::Text && operation != Arithmetic::Add) ? ArithmeticRule::Refused
               : left == Operand::Text                                          ? ArithmeticRule::Concatenate
                                                                                : ArithmeticRule::Attribute;
    }
    return NarrowArithmetic(operation, left, right);
}
} // namespace storm::script
