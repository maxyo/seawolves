#include "image_source.hpp"

#include <catch2/catch.hpp>

using storm::bi::ElementImageSource;
using storm::bi::ImageSource;

TEST_CASE("bi_image_source.picture_needs_group_and_name")
{
    REQUIRE(ElementImageSource(nullptr, "CANNONS_MANAGEMENT", "health_1") == ImageSource::Picture);
    // CL's cannon health signs before any damage: a group, no picture yet, alpha 0.
    REQUIRE(ElementImageSource(nullptr, "CANNONS_MANAGEMENT", nullptr) == ImageSource::None);
    REQUIRE(ElementImageSource("", "CANNONS_MANAGEMENT", "") == ImageSource::None);
    REQUIRE(ElementImageSource(nullptr, nullptr, "health_1") == ImageSource::None);
}

TEST_CASE("bi_image_source.texture")
{
    REQUIRE(ElementImageSource("battle_interface\\cannons.tga", nullptr, nullptr) == ImageSource::Texture);
    REQUIRE(ElementImageSource("battle_interface\\cannons.tga", "CANNONS_MANAGEMENT", nullptr) == ImageSource::Texture);
    // Both described: the picture, as the newer games' engine reads it.
    REQUIRE(ElementImageSource("battle_interface\\cannons.tga", "CANNONS_MANAGEMENT", "health_1") ==
            ImageSource::Picture);
}
