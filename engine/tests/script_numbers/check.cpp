// The script VM's two number models (src/libs/core/src/script_numbers.hpp): the narrow one of the older games, the
// wide one of Caribbean Legend's own VM, and the switch between them.
#include "script_numbers.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

#include <catch2/catch.hpp>

using storm::script::NarrowNumbers;
using storm::script::Numbers;
using storm::script::WideNumbers;

namespace
{
float floatOfBits(uint32_t bits)
{
    return std::bit_cast<float>(bits);
}
uint32_t bitsOf(double value)
{
    return std::bit_cast<uint32_t>(static_cast<float>(value));
}
} // namespace

TEST_CASE("narrow ints and floats compute as 32-bit ints and float32 did")
{
    CHECK(NarrowNumbers::addInt(2147483647, 1) == -2147483648);
    CHECK(NarrowNumbers::divInt(NarrowNumbers::addInt(2147483647, 2147483647), 2) == -1);
    CHECK(NarrowNumbers::addFloat(NarrowNumbers::addFloat(1.0, 0x1p-24), 0x1p-24) == 1.0);
    CHECK(NarrowNumbers::addFloat(NarrowNumbers::toFloat(16777217), 1.0) == 16777216.0);
    CHECK(NarrowNumbers::parseInt("4294967295") == 0);
    CHECK(NarrowNumbers::text(NarrowNumbers::parseFloat("0.1")) == "0.1000000015");
    CHECK(NarrowNumbers::appendText(NarrowNumbers::parseFloat("0.1")) == "0.1");
}

TEST_CASE("of two NaNs added or multiplied the left one is the result")
{
    const double plus = floatOfBits(0x7fc00000);
    const double minus = floatOfBits(0xffc00000);
    CHECK(bitsOf(NarrowNumbers::addFloat(plus, minus)) == 0x7fc00000);
    CHECK(bitsOf(NarrowNumbers::addFloat(minus, plus)) == 0xffc00000);
    CHECK(bitsOf(NarrowNumbers::mulFloat(plus, minus)) == 0x7fc00000);
    CHECK(bitsOf(NarrowNumbers::mulFloat(minus, plus)) == 0xffc00000);
    CHECK(bitsOf(NarrowNumbers::addFloat(1.0, minus)) == 0xffc00000);
}

TEST_CASE("a native's NaN comes back with its bits")
{
    for (const uint32_t bits : {0x7fa00001u, 0xff800001u, 0x7fc00000u, 0xffffffffu})
    {
        const double slot = storm::script::fromNativeFloat(floatOfBits(bits));
        CHECK(std::isnan(slot));
        CHECK(std::bit_cast<uint32_t>(storm::script::toNativeFloat(slot)) == bits);
    }
    CHECK(storm::script::toNativeFloat(storm::script::fromNativeFloat(0.1f)) == 0.1f);
}

namespace
{
constexpr int64_t kMin64 = std::numeric_limits<int64_t>::min();
constexpr int64_t kMax64 = std::numeric_limits<int64_t>::max();
double doubleOfBits(uint64_t bits)
{
    return std::bit_cast<double>(bits);
}
} // namespace

TEST_CASE("wide ints are 64-bit and wrap there")
{
    CHECK(WideNumbers::addInt(2147483647, 1) == 2147483648);
    CHECK(WideNumbers::addInt(kMax64, 1) == kMin64);
    CHECK(WideNumbers::subInt(kMin64, 1) == kMax64);
    CHECK(WideNumbers::mulInt(4294967296, 4294967296) == 0);
    CHECK(WideNumbers::mulInt(65536, 65536) == 4294967296);
    CHECK(WideNumbers::divInt(4294967296, 2) == 2147483648);
    CHECK(WideNumbers::divInt(-7, 2) == -3);
    CHECK(WideNumbers::modInt(-7, 3) == -1);
    CHECK(WideNumbers::divInt(kMin64, -1) == kMin64);
    CHECK(WideNumbers::modInt(kMin64, -1) == 0);
    CHECK(NarrowNumbers::divInt(-2147483647 - 1, -1) == -2147483647 - 1);
    CHECK(NarrowNumbers::modInt(-2147483647 - 1, -1) == 0);
}

TEST_CASE("wide floats are doubles")
{
    double sum = 0.0;
    for (int n = 0; n < 100000; n++)
        sum = WideNumbers::addFloat(sum, 0.01);
    CHECK(sum == 0x1.f3fffffffe5bcp+9); // 999.9999999992356
    CHECK(WideNumbers::addFloat(WideNumbers::addFloat(1.0, 0x1p-24), 0x1p-24) == 1.0 + 0x1p-23);
    CHECK(WideNumbers::mulFloat(0.1, 3.0) == 0.1 * 3.0);
    CHECK(WideNumbers::subFloat(0.1, 0.3) == 0.1 - 0.3);
    CHECK(WideNumbers::divFloat(1.0, 3.0) == 1.0 / 3.0);
    CHECK(WideNumbers::powerFloat(0.1, -2) == std::pow(0.1, -2.0));
}

TEST_CASE("wide NaN compares equal and is a zero divisor")
{
    const double nan = std::nan("");
    CHECK(WideNumbers::equalFloat(1.0, nan));
    CHECK(WideNumbers::equalFloat(nan, nan));
    CHECK(!WideNumbers::equalFloat(1.0, 2.0));
    CHECK(WideNumbers::zeroDivisor(nan));
    CHECK(WideNumbers::zeroDivisor(-0.0));
    CHECK(!WideNumbers::zeroDivisor(1e-300));
    CHECK(!NarrowNumbers::equalFloat(1.0, nan));
    CHECK(!NarrowNumbers::zeroDivisor(nan));
    CHECK(!WideNumbers::truth(nan));
    CHECK(WideNumbers::truth(0.5));
    CHECK(!NarrowNumbers::truth(0.5));
}

TEST_CASE("wide int powers with a negative exponent divide 1 by the base")
{
    CHECK(WideNumbers::powerNegative(4, -1) == 1);
    CHECK(WideNumbers::powerNegative(2, -2) == 0);
    CHECK(WideNumbers::powerNegative(1, -3) == 1);
    CHECK(WideNumbers::powerNegative(-1, -3) == 1);
    CHECK(NarrowNumbers::powerNegative(4, -1) == 4);
    CHECK(NarrowNumbers::powerNegative(-1, -3) == -1);
}

TEST_CASE("wide conversions between int and float")
{
    CHECK(WideNumbers::toFloat(16777217) == 16777217.0);
    CHECK(WideNumbers::toFloat(kMax64) == 0x1p63);
    CHECK(WideNumbers::toInt(-2.75) == -2);
    CHECK(WideNumbers::toInt(0x1.fffffffffffffp+62) == 9223372036854774784);
    CHECK(WideNumbers::toInt(-0x1p63) == kMin64);
    CHECK(WideNumbers::toInt(0x1p63) == kMin64);
    CHECK(WideNumbers::toInt(-1e300) == kMin64);
    CHECK(WideNumbers::toInt(std::nan("")) == kMin64);
}

TEST_CASE("wide text to number")
{
    CHECK(WideNumbers::parseInt("4294967295") == 4294967295);
    CHECK(WideNumbers::parseInt("-12abc") == -12);
    CHECK(WideNumbers::parseInt("99999999999999999999") == 0);
    CHECK(WideNumbers::parseInt(" 5") == 0);
    CHECK(WideNumbers::parseInt("+5") == 0);
    CHECK(WideNumbers::parseFloat("0.1") == 0.1);
    CHECK(WideNumbers::parseFloat("1.5x") == 1.5);
    CHECK(WideNumbers::parseFloat("x") == 0.0);
    CHECK(std::isinf(WideNumbers::parseFloat("1e400")));
    CHECK(WideNumbers::floatLiteral("0.1") == 0.1);
    CHECK(NarrowNumbers::floatLiteral("0.1") == 0.1f);
}

TEST_CASE("wide number to text: the shortest decimal, never an exponent, NaN as Caribbean Legend spells it")
{
    CHECK(WideNumbers::text(0.20000000298023224) == "0.20000000298023224");
    CHECK(WideNumbers::text(0.1) == "0.1");
    CHECK(WideNumbers::text(400.0) == "400");
    CHECK(WideNumbers::text(-0.5) == "-0.5");
    CHECK(WideNumbers::text(1e20) == "100000000000000000000");
    CHECK(WideNumbers::text(1e-7) == "0.0000001");
    CHECK(WideNumbers::appendText(1e20) == "100000000000000000000");
    CHECK(WideNumbers::attributeText(1.0 / 3.0) == "0.3333333333333333");
    CHECK(WideNumbers::text(doubleOfBits(0xfff8000000000000)) == "-nan(ind)");
    CHECK(WideNumbers::text(doubleOfBits(0x7ff8000000000000)) == "nan");
    CHECK(WideNumbers::text(doubleOfBits(0xfff8000000000001)) == "-nan");
    CHECK(WideNumbers::text(doubleOfBits(0x7ff0000000000001)) == "nan(snan)");
    CHECK(WideNumbers::text(-std::numeric_limits<double>::infinity()) == "-inf");
    CHECK(NarrowNumbers::attributeText(0.1f) == "0.1000000");
}

TEST_CASE("the selected model is the one every operation runs")
{
    Numbers::select(true);
    CHECK(Numbers::addInt(2147483647, 1) == 2147483648);
    CHECK(Numbers::mulFloat(0.1, 3.0) == 0.1 * 3.0);
    CHECK(Numbers::toInt(3e9) == 3000000000);
    CHECK(Numbers::parseInt("4294967295") == 4294967295);
    CHECK(Numbers::appendText(0.1) == "0.1");
    Numbers::select(false);
    CHECK(Numbers::addInt(2147483647, 1) == -2147483648);
    CHECK(Numbers::appendText(NarrowNumbers::parseFloat("0.1")) == "0.1");
    CHECK(Numbers::text(NarrowNumbers::parseFloat("0.1")) == "0.1000000015");
}
