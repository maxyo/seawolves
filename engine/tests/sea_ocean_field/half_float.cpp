// The half floats of the wave field's textures (util half_float.hpp) against glm's, every one of them.
#include "half_float.hpp"

#include <catch2/catch.hpp>

#include <cmath>
#include <cstdint>

#include <glm/gtc/packing.hpp>

TEST_CASE("half floats round to the nearest, to the even of two as near, and come back exactly")
{
    for (uint32_t bits = 0; bits < 0x10000; bits++)
    {
        const auto half = static_cast<uint16_t>(bits);
        const float value = storm::FloatFromHalf(half);
        if ((half & 0x7c00) == 0x7c00) // infinity, NaN
        {
            REQUIRE(((half & 0x3ff) ? std::isnan(value) : std::isinf(value)));
            REQUIRE(((half & 0x3ff) != 0) == std::isnan(storm::FloatFromHalf(storm::HalfFromFloat(value))));
            continue;
        }
        REQUIRE(value == glm::unpackHalf1x16(half));
        REQUIRE(storm::HalfFromFloat(value) == half);
        // Halfway to the next half away from zero (65520 after the largest: infinity) and the floats beside it.
        const float next = (half & 0x7fff) == 0x7bff ? std::copysign(65536.0f, value)
                                                     : glm::unpackHalf1x16(static_cast<uint16_t>(half + 1));
        const float middle = 0.5f * (value + next);
        REQUIRE(storm::HalfFromFloat(middle) == half + (half & 1));
        REQUIRE(storm::HalfFromFloat(std::nextafter(middle, value)) == half);
        REQUIRE(storm::HalfFromFloat(std::nextafter(middle, next)) == half + 1);
    }
}
