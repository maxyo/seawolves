// The lights a place's scripts keep by name on it, from its attributes to the lights that stay and go.
#include "placed_light.hpp"

#include "core_fake.hpp"

#include <catch2/catch.hpp>

using namespace storm;

TEST_CASE("a place's named lights: what lights nothing is left out, the kept ones are the same key and type")
{
    test::Scripts scripts;
    ATTRIBUTES &list = *scripts.variable("lights", VAR_OBJECT).GetAClass();
    ATTRIBUTES &gate = *list.VerifyAttributeClass("gate");
    gate.SetAttribute("profile", "Magic");
    gate.SetAttributeUseFloat("x", 1.0f);
    gate.SetAttributeUseFloat("y", 2.0f);
    gate.SetAttributeUseFloat("z", 3.0f);
    gate.SetAttributeUseFloat("scale", 2.5f);
    list.VerifyAttributeClass("plain")->SetAttribute("profile", "candle");
    list.VerifyAttributeClass("nameless")->SetAttributeUseFloat("x", 1.0f);
    ATTRIBUTES &out = *list.VerifyAttributeClass("out");
    out.SetAttribute("profile", "candle");
    out.SetAttributeUseFloat("scale", 0.0f);

    const std::vector<location::PlacedLight> lights = location::ReadPlacedLights(list);
    REQUIRE(lights.size() == 2);
    CHECK((lights[0].key == "gate" && lights[0].type == "Magic" && lights[0].scale == 2.5f));
    CHECK(lights[0].position == glm::vec3(1.0f, 2.0f, 3.0f));
    CHECK((lights[1].key == "plain" && lights[1].scale == 1.0f));

    CHECK(location::StillPlaced(lights, "gate", "magic"));
    CHECK_FALSE(location::StillPlaced(lights, "gate", "candle")); // another type: lit anew
    CHECK_FALSE(location::StillPlaced(lights, "out", "candle"));
}
