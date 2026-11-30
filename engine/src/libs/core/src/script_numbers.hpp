#pragma once

// The script VM's arithmetic on its wide slots (int64_t, double) (README "Script numbers").

#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>

#include <fast_float/fast_float.h>
#include <fmt/format.h>

#include "number_text.hpp"

namespace storm::script
{
// 32-bit ints and float32: the operations the VM ran before its slots were widened, on the narrowed operands, so
// every result, overflow wrap and rounding stays as it was. Slots hold only int32 and float32 values here.
struct NarrowNumbers
{
    // int32 add, subtract and multiply wrap like their 64-bit result truncated (one ring); divide does not.
    static int64_t wrap(int64_t value)
    {
        return static_cast<int32_t>(value);
    }
    static int64_t addInt(int64_t a, int64_t b)
    {
        return wrap(a + b);
    }
    static int64_t subInt(int64_t a, int64_t b)
    {
        return wrap(a - b);
    }
    static int64_t mulInt(int64_t a, int64_t b)
    {
        return wrap(a * b);
    }
    // The lowest int divided by -1 wraps (arm64's sdiv) instead of trapping as x86's idiv did.
    static int64_t divInt(int64_t a, int64_t b)
    {
        return b == -1 ? wrap(-a) : static_cast<int32_t>(a) / static_cast<int32_t>(b);
    }
    static int64_t modInt(int64_t a, int64_t b)
    {
        return b == -1 ? 0 : static_cast<int32_t>(a) % static_cast<int32_t>(b);
    }
    // | & << >> ~ on 32 bits; >> fills with zeros, and a count of 32 or more (a negative one too) gives 0
    static int64_t bitOr(int64_t a, int64_t b)
    {
        return static_cast<int32_t>(a | b);
    }
    static int64_t bitAnd(int64_t a, int64_t b)
    {
        return static_cast<int32_t>(a & b);
    }
    static int64_t shiftLeft(int64_t a, int64_t count)
    {
        return static_cast<uint32_t>(count) < 32 ? static_cast<int32_t>(static_cast<uint32_t>(a) << count) : 0;
    }
    static int64_t shiftRight(int64_t a, int64_t count)
    {
        return static_cast<uint32_t>(count) < 32 ? static_cast<int32_t>(static_cast<uint32_t>(a) >> count) : 0;
    }
    static int64_t bitNot(int64_t a)
    {
        return static_cast<int32_t>(~a);
    }
    // Of two NaNs the left one, as x86's addss/mulss on the old float32 slots gave it; the compiler may put the
    // operands of a commutative operation either way round, so the choice is made here.
    static double addFloat(double a, double b)
    {
        const auto left = static_cast<float>(a);
        return std::isnan(left) ? left : left + static_cast<float>(b);
    }
    static double subFloat(double a, double b)
    {
        return static_cast<float>(a) - static_cast<float>(b);
    }
    static double mulFloat(double a, double b)
    {
        const auto left = static_cast<float>(a);
        return std::isnan(left) ? left : left * static_cast<float>(b);
    }
    static double divFloat(double a, double b)
    {
        return static_cast<float>(a) / static_cast<float>(b);
    }
    static bool equalFloat(double a, double b)
    {
        return a == b;
    }
    // a divisor the VM refuses with "Divide by zero"
    static bool zeroDivisor(double value)
    {
        return value == 0;
    }
    static double toFloat(int64_t value)
    {
        return static_cast<float>(static_cast<int32_t>(value));
    }
    static int64_t toInt(double value)
    {
        return static_cast<int32_t>(static_cast<float>(value));
    }
    // A prefix of digits; 0 when there is none or it is outside int32.
    static int64_t parseInt(std::string_view text)
    {
        int32_t value = 0;
        std::from_chars(text.data(), text.data() + text.size(), value);
        return value;
    }
    static double parseFloat(std::string_view text)
    {
        float value = 0.0f;
        fast_float::from_chars(text.data(), text.data() + text.size(), value);
        return value;
    }
    // string(x) and every conversion of a float to text
    static std::string text(double value)
    {
        char buffer[64];
#ifdef __ANDROID__
        snprintf(buffer, sizeof(buffer), "%.10g", value);
#else
        gcvt(value, 10, buffer);
#endif
        return buffer;
    }
    // "text" + x: the shortest text of the float32
    static std::string appendText(double value)
    {
        return fmt::format("{}", static_cast<float>(value));
    }
    // a float literal of a script
    static double floatLiteral(const char *text)
    {
        return static_cast<float>(atof(text));
    }
    // a float tested by if and while: converted to an int first
    static bool truth(double value)
    {
        return toInt(value) != 0;
    }
    // a float operand of &&, || and bool(): any nonzero value, a NaN too
    static bool boolOperand(double value)
    {
        return value != 0;
    }
    // !x of a float: converted to an int first
    static bool isZero(double value)
    {
        return toInt(value) == 0;
    }
    // an int to the power of a negative exponent
    static int64_t powerNegative(int64_t base, int64_t exponent)
    {
        return exponent == -1 ? base : divInt(1, base);
    }
    // a float to the power of a nonzero exponent: repeated float32 steps; a negative one gives 1 / base (-1: base)
    static double powerFloat(double base, int64_t exponent)
    {
        double value = base;
        if (exponent > 0)
            for (int64_t n = exponent - 1; n > 0; --n)
                value = mulFloat(value, base);
        else if (exponent < -1)
            value = divFloat(1.0, base);
        return value;
    }
    // a float stored as an attribute's text: printf("%.7f") of the float32
    static std::string attributeText(double value)
    {
        char buffer[kFixed7Size];
        return {buffer, FormatFixed7(static_cast<float>(value), buffer)};
    }
};

// 64-bit ints and doubles, as Caribbean Legend's own VM computes them.
struct WideNumbers
{
    static int64_t wrap(int64_t value)
    {
        return value;
    }
    static int64_t addInt(int64_t a, int64_t b)
    {
        return static_cast<int64_t>(static_cast<uint64_t>(a) + static_cast<uint64_t>(b));
    }
    static int64_t subInt(int64_t a, int64_t b)
    {
        return static_cast<int64_t>(static_cast<uint64_t>(a) - static_cast<uint64_t>(b));
    }
    static int64_t mulInt(int64_t a, int64_t b)
    {
        return static_cast<int64_t>(static_cast<uint64_t>(a) * static_cast<uint64_t>(b));
    }
    // The lowest int divided by -1 traps in Caribbean Legend (idiv); here it wraps as arm64's sdiv does.
    static int64_t divInt(int64_t a, int64_t b)
    {
        return b == -1 ? subInt(0, a) : a / b;
    }
    static int64_t modInt(int64_t a, int64_t b)
    {
        return b == -1 ? 0 : a % b;
    }
    // the same rules on 64 bits, as Caribbean Legend
    static int64_t bitOr(int64_t a, int64_t b)
    {
        return a | b;
    }
    static int64_t bitAnd(int64_t a, int64_t b)
    {
        return a & b;
    }
    static int64_t shiftLeft(int64_t a, int64_t count)
    {
        return static_cast<uint64_t>(count) < 64 ? static_cast<int64_t>(static_cast<uint64_t>(a) << count) : 0;
    }
    static int64_t shiftRight(int64_t a, int64_t count)
    {
        return static_cast<uint64_t>(count) < 64 ? static_cast<int64_t>(static_cast<uint64_t>(a) >> count) : 0;
    }
    static int64_t bitNot(int64_t a)
    {
        return ~a;
    }
    static double addFloat(double a, double b)
    {
        return a + b;
    }
    static double subFloat(double a, double b)
    {
        return a - b;
    }
    static double mulFloat(double a, double b)
    {
        return a * b;
    }
    static double divFloat(double a, double b)
    {
        return a / b;
    }
    // ucomisd + jne: a NaN on either side compares equal (and != is false)
    static bool equalFloat(double a, double b)
    {
        return a == b || std::isnan(a) || std::isnan(b);
    }
    // ucomisd against 0.0 + jne: a NaN divisor takes the zero path too
    static bool zeroDivisor(double value)
    {
        return value == 0 || std::isnan(value);
    }
    static double toFloat(int64_t value)
    {
        return static_cast<double>(value);
    }
    // cvttsd2si: truncation; NaN and values outside int64 give INT64_MIN (arm64 would saturate).
    static int64_t toInt(double value)
    {
        constexpr double kLimit = 9223372036854775808.0; // 2^63
        if (!(value >= -kLimit && value < kLimit))
            return std::numeric_limits<int64_t>::min();
        return static_cast<int64_t>(value);
    }
    static int64_t parseInt(std::string_view text)
    {
        int64_t value = 0;
        std::from_chars(text.data(), text.data() + text.size(), value);
        return value;
    }
    static double parseFloat(std::string_view text)
    {
        double value = 0.0;
        fast_float::from_chars(text.data(), text.data() + text.size(), value);
        return value;
    }
    // The shortest decimal that reads back as the same double, never with an exponent; a NaN as MSVC's to_chars
    // spells it (the game's text).
    static std::string text(double value)
    {
        if (std::isnan(value))
        {
            const auto bits = std::bit_cast<uint64_t>(value);
            if (bits == 0xfff8000000000000)
                return "-nan(ind)";
            const bool quiet = (bits & 0x0008000000000000) != 0;
            return std::string(std::signbit(value) ? "-" : "") + (quiet ? "nan" : "nan(snan)");
        }
        char buffer[400]; // DBL_MAX in fixed notation has 309 digits
        return {buffer, std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::fixed).ptr};
    }
    static std::string appendText(double value)
    {
        return text(value);
    }
    // a text compared with a number, as Caribbean Legend reads it: blanks and one + skipped, then a double; 0 if none
    static double comparedText(std::string_view text)
    {
        const auto start = text.find_first_not_of(" \t");
        if (start == std::string_view::npos)
            return 0.0;
        text.remove_prefix(start + (text[start] == '+' ? 1 : 0));
        double value = 0.0;
        if (fast_float::from_chars(text.data(), text.data() + text.size(), value).ec != std::errc{})
            return 0.0;
        return value;
    }
    static std::string attributeText(double value)
    {
        return text(value);
    }
    static double floatLiteral(const char *text)
    {
        return atof(text);
    }
    static bool truth(double value)
    {
        return value != 0 && !std::isnan(value);
    }
    // as if and while: a NaN is false
    static bool boolOperand(double value)
    {
        return truth(value);
    }
    // ucomisd against 0.0 + jne: a NaN is zero
    static bool isZero(double value)
    {
        return value == 0 || std::isnan(value);
    }
    static double powerFloat(double base, int64_t exponent)
    {
        return std::pow(base, static_cast<double>(exponent));
    }
    // 1 divided by the base |exponent| - 1 times
    static int64_t powerNegative(int64_t base, int64_t exponent)
    {
        int64_t value = 1;
        for (int64_t n = -exponent - 1; n > 0; --n)
            value = divInt(value, base);
        return value;
    }
};

// The model of the running game, set with its profile (game_profile.cpp). Each operation names itself once, so a
// forwarder cannot call the other operation of a model.
class Numbers
{
  public:
    static void select(bool wide)
    {
        wide_ = wide;
    }
    static bool wide()
    {
        return wide_;
    }

#define STORM_NUMBERS_OPERATION(name)                                                                                  \
    template <typename... Arguments> static auto name(const Arguments &...arguments)                                   \
    {                                                                                                                  \
        return wide_ ? WideNumbers::name(arguments...) : NarrowNumbers::name(arguments...);                            \
    }
    STORM_NUMBERS_OPERATION(wrap)
    STORM_NUMBERS_OPERATION(addInt)
    STORM_NUMBERS_OPERATION(subInt)
    STORM_NUMBERS_OPERATION(mulInt)
    STORM_NUMBERS_OPERATION(divInt)
    STORM_NUMBERS_OPERATION(modInt)
    STORM_NUMBERS_OPERATION(bitOr)
    STORM_NUMBERS_OPERATION(bitAnd)
    STORM_NUMBERS_OPERATION(shiftLeft)
    STORM_NUMBERS_OPERATION(shiftRight)
    STORM_NUMBERS_OPERATION(bitNot)
    STORM_NUMBERS_OPERATION(addFloat)
    STORM_NUMBERS_OPERATION(subFloat)
    STORM_NUMBERS_OPERATION(mulFloat)
    STORM_NUMBERS_OPERATION(divFloat)
    STORM_NUMBERS_OPERATION(equalFloat)
    STORM_NUMBERS_OPERATION(zeroDivisor)
    STORM_NUMBERS_OPERATION(toFloat)
    STORM_NUMBERS_OPERATION(toInt)
    STORM_NUMBERS_OPERATION(parseInt)
    STORM_NUMBERS_OPERATION(parseFloat)
    STORM_NUMBERS_OPERATION(text)
    STORM_NUMBERS_OPERATION(appendText)
    STORM_NUMBERS_OPERATION(attributeText)
    STORM_NUMBERS_OPERATION(floatLiteral)
    STORM_NUMBERS_OPERATION(truth)
    STORM_NUMBERS_OPERATION(boolOperand)
    STORM_NUMBERS_OPERATION(isZero)
    STORM_NUMBERS_OPERATION(powerNegative)
    STORM_NUMBERS_OPERATION(powerFloat)
#undef STORM_NUMBERS_OPERATION

  private:
    static inline bool wide_ = false;
};

// The interface to natives and entity code (VDATA) is 32-bit: values cross it narrowed.
inline int32_t toNativeInt(int64_t value)
{
    return static_cast<int32_t>(value);
}
// A NaN crosses by its bits (sign, payload), so a signalling NaN keeps its quiet bit clear: the float <-> double
// conversions would set it, and a native's or a save's float must come back as it went in.
inline double fromNativeFloat(float value)
{
    if (!std::isnan(value))
        return value;
    const auto bits = std::bit_cast<uint32_t>(value);
    return std::bit_cast<double>(uint64_t{bits >> 31} << 63 | uint64_t{0x7ff} << 52 | uint64_t{bits & 0x7fffff} << 29);
}
inline float toNativeFloat(double value)
{
    if (!std::isnan(value))
        return static_cast<float>(value);
    const auto bits = std::bit_cast<uint64_t>(value);
    return std::bit_cast<float>(static_cast<uint32_t>(bits >> 63 << 31 | 0x7f800000 | (bits >> 29 & 0x7fffff)));
}
} // namespace storm::script
