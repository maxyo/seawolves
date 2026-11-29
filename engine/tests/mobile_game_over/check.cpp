// The pictures a game shows as its "Game Over Picture" that end the game (mobile_game_over.hpp).
#include "mobile_game_over.hpp"

#include <catch2/catch.hpp>

TEST_CASE("mobile_game_over")
{
    using storm::mobile::GameOverKind;
    CHECK(GameOverKind("loading\\seadeath.tga") == "sea");
    CHECK(GameOverKind("loading\\Death.tga") == "land");
    CHECK(GameOverKind("loading/finalbad2.tga") == "defeat");
    CHECK(GameOverKind("finalbad1.tga") == "defeat");
    // Caribbean Legend's loading picture on its way to the main menu is no end of the game.
    CHECK(!GameOverKind("loading\\Start_Loading.tga"));
    CHECK(!GameOverKind("loading\\mydeath.tga"));
    CHECK(!GameOverKind(""));
}
