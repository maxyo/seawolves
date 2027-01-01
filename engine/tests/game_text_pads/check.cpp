// The room a game's texts hold with characters its font draws as nothing (game_text_pads.hpp), and the texts that
// reach the interface as the game's messages.
#include <platform/android_ui.hpp>

#include <string>
#include <vector>

#include <catch2/catch.hpp>

using storm::game_text::SetPads;
using storm::game_text::Unpadded;

namespace
{
std::vector<std::string> told;
}
namespace storm::android::ui
{
void toast(const std::string &text, const std::string &, const storm::ui::hud::Picture &)
{
    told.push_back(text);
}
} // namespace storm::android::ui

TEST_CASE("game_text_pads.text")
{
    CHECK(Unpadded("осталось ~3") == "осталось ~3"); // no pads known: a game without them, a check without fonts
    SetPads("~");
    CHECK(Unpadded("Найдена вещь ~Кольцо") == "Найдена вещь Кольцо");
    CHECK(Unpadded("Медь.~Блестит") == "Медь. Блестит");
    CHECK(Unpadded("~~~~  $12\nвес ~\n~\n ~ тара") == "$12\nвес\n\nтара");
    CHECK(Unpadded("~а\t~5~") == "а\t5");
    CHECK(Unpadded("  два  пробела  ") == "  два  пробела  "); // the game's own spaces stay
    CHECK(Unpadded("~") == "");
    SetPads("~^");
    CHECK(Unpadded("а^~б") == "а б");
    SetPads({});
}

TEST_CASE("game_text_pads.message")
{
    SetPads("~");
    told.clear();
    storm::android::publishGameMessage("Найдена вещь ~Кольцо");
    SetPads({});
    CHECK(told == std::vector<std::string>{"Найдена вещь Кольцо"});
}
