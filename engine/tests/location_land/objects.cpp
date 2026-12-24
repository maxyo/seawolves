// Object containers (object_container/include/object_library.hpp): the object library's file and the expansion of a
// container's locators into props. "[corpus]" reads the library of the installed game in $STORM_GAME_DIR.
#include "object_library.hpp"
#include "prop_lights.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include "istring.hpp"

#include <catch2/catch.hpp>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <set>

using namespace storm::location;

namespace
{
glm::mat4 At(float x, float y, float z)
{
    glm::mat4 m(1.0f);
    m[3] = glm::vec4(x, y, z, 1.0f);
    return m;
}
} // namespace

TEST_CASE("the object library maps groups to models, any case")
{
    const auto library = ParseObjectLibrary(R"({"Crate": "crate_big", "lamp": "Lamp_02"})");
    REQUIRE(library.valid);
    CHECK(library.errors.empty());
    CHECK(library.models.size() == 2);
    const ContainerLocator locators[] = {{"CRATE", "c1", At(1, 0, 0)}, {"Lamp", "l1", At(0, 2, 0)}};
    const auto expansion = ExpandContainer(locators, library);
    REQUIRE(expansion.instances.size() == 2);
    CHECK(expansion.instances[0].model == "crate_big");
    CHECK(expansion.instances[1].model == "Lamp_02");
    CHECK(expansion.instances[1].transform[3][1] == 2.0f);
    CHECK(expansion.problems.empty());
}

TEST_CASE("a decor locator names its placement and its prop, any other its prop by the group")
{
    const auto library = ParseObjectLibrary(R"({"plate_01": "plate_01"})");
    const std::string uuid = "0f0e0d0c-1111-2222-3333-444455556666";
    const auto decor = PlacedLocator("Decor", uuid + "@plate_01", At(0, 0, 3));
    CHECK(decor.group == "plate_01");
    CHECK(decor.name == uuid);
    CHECK(decor.transform[3][2] == 3.0f);
    CHECK(ExpandContainer(std::array{decor}, library).instances.size() == 1);

    CHECK(PlacedLocator("lamp", uuid + "@plate_01", At(0, 0, 0)).group == "lamp");
    // Without the prop's name it stays what it is, for the expansion to report.
    const auto nameless = PlacedLocator("decor", uuid + "@", At(0, 0, 0));
    CHECK(nameless.group == "decor");
    CHECK(ExpandContainer(std::array{nameless}, library).problems.size() == 1);
}

TEST_CASE("entries the library cannot use are reported and left out, the rest is kept")
{
    const auto library = ParseObjectLibrary(R"({"a": "m1", "A": "m2", "b": 3, "": "m4", "c": "", "d": "m5"})");
    REQUIRE(library.valid);
    CHECK(library.models.size() == 1);
    CHECK(library.models.count("d") == 1);
    CHECK(library.errors.size() == 5); // a and A, b, the empty group, the empty model
}

TEST_CASE("a library that is not a JSON object is refused")
{
    CHECK_FALSE(ParseObjectLibrary("{\"a\": ").valid);
    CHECK_FALSE(ParseObjectLibrary("[\"a\"]").valid);
    CHECK_FALSE(ParseObjectLibrary("[\"a\"]").errors.empty());
}

TEST_CASE("a container places one prop per locator of a known group, nothing else")
{
    const auto library = ParseObjectLibrary(R"({"barrel": "barrel_01"})");
    glm::mat4 broken = At(0, 0, 0);
    broken[3][0] = std::numeric_limits<float>::quiet_NaN();
    const ContainerLocator locators[] = {
        {"barrel", "b1", At(1, 0, 0)}, {"barrel", "b2", At(2, 0, 0)}, {"barrel", "B1", At(3, 0, 0)},
        {"barrel", "b3", broken},      {"rope", "r1", At(4, 0, 0)},   {"rope", "r2", At(5, 0, 0)},
    };
    const auto expansion = ExpandContainer(locators, library);
    REQUIRE(expansion.instances.size() == 2);
    CHECK(expansion.instances[0].locator == "b1");
    CHECK(expansion.instances[1].transform[3][0] == 2.0f);
    // the duplicate b1, the non-finite b3 and the unknown group once
    CHECK(expansion.problems.size() == 3);
}

TEST_CASE("the object library of an installed game", "[.corpus]")
{
    namespace fs = std::filesystem;
    const char *root = std::getenv("STORM_GAME_DIR");
    if (!root || !*root)
    {
        std::puts("NOT_RUN: set STORM_GAME_DIR to an installed game");
        std::exit(77);
    }
    fs::path file, models;
    for (const auto &entry : fs::recursive_directory_iterator(root))
    {
        const auto relative = storm::AsciiLower(fs::relative(entry.path(), root).generic_string());
        if (relative == "resource/ini/location_objects.json")
            file = entry.path();
        else if (relative == "resource/models/object")
            models = entry.path();
    }
    if (file.empty())
    {
        std::puts("NOT_RUN: this game has no resource/ini/location_objects.json");
        std::exit(77);
    }
    std::ifstream in(file, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto library = ParseObjectLibrary(text);
    REQUIRE(library.valid);
    for (const auto &error : library.errors)
        std::printf("library: %s\n", error.c_str());
    CHECK(library.errors.empty());
    REQUIRE_FALSE(models.empty());
    std::set<std::string> present;
    for (const auto &entry : fs::directory_iterator(models))
        present.insert(storm::AsciiLower(entry.path().filename().string()));
    int missing = 0;
    for (const auto &[group, model] : library.models)
        if (!present.contains(storm::AsciiLower(model + ".gm")))
        {
            std::printf("model of group %s is missing: %s.gm\n", group.c_str(), model.c_str());
            ++missing;
        }
    std::printf("%zu object definitions, %d without a model file\n", library.models.size(), missing);
    CHECK(missing == 0);
}

TEST_CASE("a turned and scaled prop's light and flame stand at its locator where the prop is drawn")
{
    // A wall candle turned a quarter round (its front, +z, faces +x) and drawn 1.5 times its size.
    const glm::mat4 placed = glm::scale(
        glm::rotate(At(5.0f, 1.0f, 2.0f), glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f)), glm::vec3(1.5f));
    const std::vector<ContainerLocator> locators{{"candles", "candle01", At(0.0f, 0.1f, 0.2f)},
                                                 {"candles_p", "candle01", At(0.0f, 0.1f, 0.2f)}};
    PropLightingRules rules;
    rules.light_group = "candle";
    const PropLighting lit = PropLightingOf(locators, placed, rules);
    REQUIRE(lit.lights.size() == 1);
    CHECK(lit.lights[0].position.x == Approx(5.3f));
    CHECK(lit.lights[0].position.y == Approx(1.15f));
    CHECK(lit.lights[0].position.z == Approx(2.0f).margin(1e-5));
    REQUIRE(lit.flames.size() == 1);
    CHECK(lit.flames[0].position.x == Approx(5.3f));
    CHECK(lit.flames[0].position.y == Approx(1.15f + 0.04f * 1.5f));
    CHECK(lit.flames[0].position.z == Approx(2.0f).margin(1e-5));
}

TEST_CASE("a prop lights its light locators with the prefab's type and burns its flame locators")
{
    const glm::mat4 scaled = glm::scale(At(10.0f, 1.0f, 0.0f), glm::vec3(2.0f));
    const std::vector<ContainerLocator> locators{{"candles", "candle01", At(0.0f, 0.2f, 0.0f)},
                                                 {"candles_p", "candle01", At(0.0f, 0.2f, 0.0f)},
                                                 {"sound", "s", At(0.0f, 0.5f, 0.0f)},
                                                 {"heaters_p", "h", At(0.0f, 0.0f, 0.0f)}};
    PropLightingRules rules;
    rules.light_group = "candelabrum";
    rules.group_type = [](const std::string &group) {
        return group == "candles" ? std::string("candle") : std::string();
    };
    PropLighting lit = PropLightingOf(locators, scaled, rules);
    REQUIRE(lit.lights.size() == 1);
    CHECK(lit.lights[0].type == "candelabrum");
    CHECK(lit.lights[0].position.y == Approx(1.4f));
    REQUIRE(lit.flames.size() == 2);
    CHECK(lit.flames[0].effect == "locator_candles_p");
    CHECK(lit.flames[0].type == "candelabrum");
    CHECK(lit.flames[0].position.y == Approx(1.4f + 0.04f * 2.0f));
    CHECK(lit.flames[1].effect == "locator_heater_fire");

    SECTION("without a prefab type the place's type of the group; a camp-fire place burns heaters twice")
    {
        rules.light_group.clear();
        rules.landfire = true;
        lit = PropLightingOf(locators, scaled, rules);
        REQUIRE(lit.lights.size() == 1);
        CHECK(lit.lights[0].type == "candle");
        REQUIRE(lit.flames.size() == 3);
        CHECK(lit.flames[1].effect == "locator_heater_landfire");
        CHECK(lit.flames[2].position.y == Approx(1.0f + 0.30f * 2.0f));
    }
    SECTION("a light locator without any type is reported, not lit")
    {
        rules.light_group.clear();
        rules.group_type = nullptr;
        rules.heaters_disabled = true;
        lit = PropLightingOf(locators, scaled, rules);
        CHECK(lit.lights.empty());
        CHECK(lit.problems.size() == 1);
        CHECK(lit.flames.size() == 1);
    }
}
