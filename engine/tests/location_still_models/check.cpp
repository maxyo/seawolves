// Which models of a place stand still, and when the lights must draw what they keep of them again
// (Location::MarkStillModels).
#include "still_models.hpp"

#include <catch2/catch.hpp>

using storm::location::StillModels;

namespace
{
glm::mat4 At(float x)
{
    glm::mat4 m(1.0f);
    m[3][0] = x;
    return m;
}
} // namespace

TEST_CASE("a model stands still once it is seen in the same place twice, and the lights hear of it")
{
    StillModels models;
    REQUIRE(models.begin(7));
    CHECK_FALSE(models.see(1, At(0), true).now);
    CHECK_FALSE(models.end());
    REQUIRE(models.begin(7)); // the same signature, but one is not known yet
    CHECK(models.see(1, At(0), true).now);
    CHECK(models.end()); // it may have come where the camera does not see it
    CHECK_FALSE(models.begin(7));
}

TEST_CASE("one that leaves, hides or moves is drawn again")
{
    StillModels models;
    for (int look = 0; look < 2; ++look)
    {
        models.begin(7);
        models.see(1, At(0), true);
        models.see(2, At(5), true);
        models.end();
    }
    SECTION("gone")
    {
        REQUIRE(models.begin(8));
        CHECK(models.see(1, At(0), true).now);
        CHECK(models.end());
    }
    SECTION("hidden")
    {
        REQUIRE(models.begin(8));
        CHECK(models.see(1, At(0), true).now);
        const auto mark = models.see(2, At(5), false);
        CHECK((mark.before && !mark.now));
        CHECK(models.end());
    }
    SECTION("moved")
    {
        REQUIRE(models.begin(8));
        CHECK(models.see(1, At(0), true).now);
        const auto mark = models.see(2, At(6), true);
        CHECK((mark.before && !mark.now));
        CHECK(models.end());
    }
    SECTION("only the signature is new")
    {
        REQUIRE(models.begin(8));
        CHECK(models.see(1, At(0), true).now);
        CHECK(models.see(2, At(5), true).now);
        CHECK_FALSE(models.end());
    }
}

TEST_CASE("one that moves in every frame is never still and never has the lights draw again")
{
    StillModels models;
    for (int frame = 1; frame < 6; ++frame)
    {
        REQUIRE(models.begin(static_cast<uint64_t>(frame)));
        CHECK_FALSE(models.see(1, At(static_cast<float>(frame)), true).now);
        CHECK_FALSE(models.end());
    }
}
