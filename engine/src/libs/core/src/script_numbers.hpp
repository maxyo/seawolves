#pragma once

// The script VM's arithmetic on its wide slots (int64_t, double) (README "Script numbers").

#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

#include <fast_float/fast_float.h>
#include <fmt/format.h>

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
    static int64_t divInt(int64_t a, int64_t b)
    {
        return static_cast<int32_t>(a) / static_cast<int32_t>(b);
    }
    static int64_t modInt(int64_t a, int64_t b)
    {
        return static_cast<int32_t>(a) % static_cast<int32_t>(b);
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
};

// The model the VM runs: the narrow one for every game until a profile selects another.
using Numbers = NarrowNumbers;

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
