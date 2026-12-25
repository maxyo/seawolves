// The additions to a game's screen (xinterface/src/screen_additions.cpp) on a small layout: what they make of the
// screen they describe, and that a screen that differs gets none of them.
#include "screen_additions.hpp"

#include <catch2/catch.hpp>

namespace
{
constexpr std::string_view kScreen = "\r\n[MAIN]\r\n"
                                     "item = 100,FRAME,PANEL\r\n"
                                     ";item = 120,SLIDER,OLD_SLIDE\r\n"
                                     "item = 120,SLIDER,FIRST_SLIDE\r\n"
                                     "start = FIRST_SLIDE\r\n"
                                     "\r\n[TITLES]\r\n"
                                     "string\t= Head,pos:{206,42}\r\n"
                                     "string = First,pos:{140,71}\r\n"
                                     "string = Other,pos:{617,42}\r\n"
                                     "[FIRST_SLIDE]\r\n"
                                     "position = 146,74,331,89\r\n"
                                     "command = upstep,select:OK\r\n";

constexpr std::string_view kDescription = R"({
    "screen": "RESOURCE\\INI\\INTERFACES\\Options.ini",
    "sections": ["[OUR_TITLES]", "font = small", "[OUR_TAB]", "position = 20,44,113,69"],
    "edits": [
        {"section": "MAIN", "expect": ["item = *,SLIDER,FIRST_SLIDE"],
         "add": ["item = 120,PICTURE,OUR_TAB", "item = 120,STRINGCOLLECTION,OUR_TITLES"]},
        {"section": "TITLES", "remove": ["string = Head,*"], "move": {"string = First,*": "OUR_TITLES"}},
        {"section": "FIRST_SLIDE", "expect": ["position = 146,74,331,89"],
         "replace": {"command = upstep,*": "command = upstep,select:OUR_TAB"}}
    ]})";

storm::xi::ExtendedScreen Extend(std::string screen, std::string_view was = "", std::string_view is = "")
{
    if (!was.empty())
        screen.replace(screen.find(was), was.size(), is);
    return storm::xi::ExtendScreen(screen, storm::xi::ParseScreenAdditions("options.json", kDescription));
}
} // namespace

TEST_CASE("screen_additions.added")
{
    CHECK(storm::xi::ParseScreenAdditions("options.json", kDescription).screen ==
          "resource/ini/interfaces/options.ini");
    const auto screen = Extend(std::string(kScreen));
    REQUIRE(screen.differences.empty());
    CHECK(screen.text == "[MAIN]\n"
                         "item = 100,FRAME,PANEL\n"
                         ";item = 120,SLIDER,OLD_SLIDE\n"
                         "item = 120,SLIDER,FIRST_SLIDE\n"
                         "start = FIRST_SLIDE\n"
                         "item = 120,PICTURE,OUR_TAB\n"
                         "item = 120,STRINGCOLLECTION,OUR_TITLES\n"
                         "[TITLES]\n"
                         "string = Other,pos:{617,42}\n"
                         "[FIRST_SLIDE]\n"
                         "position = 146,74,331,89\n"
                         "command = upstep,select:OUR_TAB\n"
                         "[OUR_TITLES]\n"
                         "font = small\n"
                         "string = First,pos:{140,71}\n"
                         "[OUR_TAB]\n"
                         "position = 20,44,113,69\n");
}

TEST_CASE("screen_additions.foreign_screen")
{
    const auto refused = [](std::string_view was, std::string_view is, const std::string &difference) {
        const auto screen = Extend(std::string(kScreen), was, is);
        CAPTURE(difference);
        CHECK(screen.text.empty());
        CHECK(screen.differences == std::vector<std::string>{difference});
    };
    refused("146,74,331,89", "146,84,331,99", R"([FIRST_SLIDE] has no line "position = 146,74,331,89")");
    refused("SLIDER,FIRST_SLIDE", "SLIDER,GAMMA", R"([MAIN] has no line "item = *,SLIDER,FIRST_SLIDE")");
    refused("string\t= Head", "string = Caption", R"([TITLES] has no line "string = Head,*")");
    refused("string = Other", "string = First", R"([TITLES] has 2 lines "string = First,*")");
    refused("[TITLES]", "[CAPTIONS]", "there is no section [TITLES]");
    refused("[MAIN]", "[OUR_TAB]\r\n[MAIN]", "the screen has a section [OUR_TAB] of its own");
}

TEST_CASE("screen_additions.defects")
{
    CHECK_THROWS(storm::xi::ParseScreenAdditions("options.json", R"({"screen": "a.ini", "edits": []})"));
    CHECK_THROWS(storm::xi::ParseScreenAdditions(
        "options.json",
        R"({"screen": "a.ini", "sections": [], "edits": [{"section": "A", "move": {"b = *": "NOWHERE"}}]})"));
}
