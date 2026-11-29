#include "projection.hpp"

#include <catch2/catch.hpp>

#include <cmath>

using storm::render::ProjectionScaleFor;

namespace
{
float Degrees(float scale)
{
    return 2.0f * std::atan(1.0f / scale) * 57.29578f;
}
} // namespace

TEST_CASE("both rules agree on a 16:9 picture")
{
    const auto legacy = ProjectionScaleFor(1.285f, 9.0f / 16.0f, false);
    const auto cl = ProjectionScaleFor(1.285f, 9.0f / 16.0f, true);
    CHECK(cl.x == Approx(legacy.x));
    CHECK(cl.y == Approx(legacy.y));
}

TEST_CASE("a 20:9 phone: Caribbean Legend keeps the vertical angle and sees wider, the legacy rule the horizontal")
{
    const auto legacy = ProjectionScaleFor(1.285f, 9.0f / 20.0f, false);
    const auto cl = ProjectionScaleFor(1.285f, 9.0f / 20.0f, true);
    CHECK(Degrees(legacy.x) == Approx(73.6f).margin(0.1f));
    CHECK(Degrees(legacy.y) == Approx(37.2f).margin(0.1f));
    CHECK(Degrees(cl.x) == Approx(86.2f).margin(0.1f));
    CHECK(Degrees(cl.y) == Approx(45.7f).margin(0.1f));
}

TEST_CASE("a 4:3 picture: Caribbean Legend's is narrower than the legacy one")
{
    const auto legacy = ProjectionScaleFor(1.285f, 3.0f / 4.0f, false);
    const auto cl = ProjectionScaleFor(1.285f, 3.0f / 4.0f, true);
    CHECK(Degrees(cl.y) == Approx(45.7f).margin(0.1f));
    CHECK(Degrees(cl.x) < Degrees(legacy.x));
}
