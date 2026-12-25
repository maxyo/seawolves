// The skins of characters (location/src/character_skins.hpp) over a game's folders written here.
#include "character_skins.hpp"

#include <catch2/catch.hpp>

#include <map>

using storm::location::CharacterSkins;

namespace
{
// A path the game has: a file with its text, a folder with none.
const std::map<std::string, std::string> kGame = {
    {"resource\\skins\\characters\\anna\\", ""},
    {"resource\\skins\\characters\\boris\\", ""},
    {"resource\\skins\\characters\\anna\\outfits.json", R"({"costume_items": ["Coat2"]})"},
    {"resource\\skins\\characters\\anna\\basic_clothes_skins\\red\\scheme.json",
     R"({"names": {"russian": "Красный", "english": "Red"}, "blocked": true,
         "models": {"Anna_1": {"textures": {"Anna_Body.dds": "body.dds", "props\\belt.tga.tx": "belt.dds"}}}})"},
    {"resource\\skins\\characters\\anna\\basic_clothes_skins\\red\\body.dds", ""},
    {"resource\\skins\\characters\\anna\\basic_clothes_skins\\red\\belt.dds", ""},
    {"resource\\skins\\characters\\anna\\basic_clothes_skins\\torn\\scheme.json",
     R"({"models": {"Anna_1": {"textures": {"Anna_Body.dds": "lost.dds"}}}})"},
};

// Steps back out of a folder, as a disk does.
std::string Resolved(std::string path)
{
    for (size_t back; (back = path.find("\\..\\")) != std::string::npos;)
    {
        const size_t folder = path.rfind('\\', back - 1);
        path.erase(folder, back + 3 - folder);
    }
    return path;
}

CharacterSkins Skins()
{
    return CharacterSkins({[](const std::string &path) { return kGame.contains(Resolved(path)); },
                           [](const std::string &path) { return kGame.at(Resolved(path)); }});
}

const std::string kClothes = "resource\\skins\\characters\\anna\\basic_clothes_skins\\";
} // namespace

TEST_CASE("a character wears its own skins, the hero those of the one he is")
{
    CHECK(Skins().Owner("Anna", "") == "anna");
    CHECK(Skins().Owner("Boris", "Anna_1,Anna_2") == "boris");
    CHECK(Skins().Owner("Hero", "Anna_1,Boris_2") == "anna");
    CHECK(Skins().Owner("Hero", "").empty());
    CHECK(Skins().Owner("Sailor", "Sailor_1").empty());
    CHECK(Skins().Owner("..\\characters\\anna", "").empty());
}

TEST_CASE("an item worn over the clothes is painted instead of them when it has skins of its own")
{
    CHECK(Skins().CostumeItem("anna", "coat2") == "Coat2");
    CHECK(Skins().CostumeItem("anna", "cuirass").empty());
    CHECK(Skins().CostumeItem("boris", "coat2").empty());

    const auto clothes = Skins().Wearing("anna", "cuirass");
    CHECK(clothes.catalogue == kClothes);
    CHECK(clothes.attribute == "skin");
    const auto coat = Skins().Wearing("anna", "coat2");
    CHECK(coat.catalogue == "resource\\skins\\characters\\anna\\costume_skins\\Coat2\\");
    CHECK(coat.attribute == "costumeSkins.Coat2");

    CHECK(Skins().Catalogue(true, "hat4", "") == "resource\\skins\\items\\hat4\\");
    CHECK(Skins().Catalogue(false, "", "").empty());
}

TEST_CASE("a skin is named in the player's language, for the models it fits")
{
    CHECK(Skins().Name(kClothes, "red", "anna_1", "Russian") == "Красный");
    CHECK(Skins().Name(kClothes, "red", "", "german") == "Red");
    CHECK(Skins().Name(kClothes, "red", "Anna_2", "russian").empty());
    CHECK(Skins().Name(kClothes, "blue", "Anna_1", "russian").empty());
    CHECK(Skins().Name(kClothes, "torn", "Anna_1", "russian") == "torn");
}

TEST_CASE("a skin's files stand for the model's textures by their base names")
{
    const auto red = Skins().Textures(kClothes, "red", "ANNA_1");
    REQUIRE(red);
    CHECK(*red == std::map<std::string, std::string>{{"anna_body", kClothes + "red\\body.dds"},
                                                     {"belt", kClothes + "red\\belt.dds"}});
    CHECK_FALSE(Skins().Textures(kClothes, "red", "Anna_2"));
    CHECK_FALSE(Skins().Textures(kClothes, "torn", "Anna_1"));
    CHECK_FALSE(Skins().Textures(kClothes, "..\\basic_clothes_skins\\red", "Anna_1"));
}
