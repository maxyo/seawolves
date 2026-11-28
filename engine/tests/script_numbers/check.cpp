// The script VM's number model on its wide slots (src/libs/core/src/script_numbers.hpp).
#include "script_numbers.hpp"

#include <bit>
#include <cmath>
#include <cstdint>

#include <catch2/catch.hpp>

using storm::script::NarrowNumbers;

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
