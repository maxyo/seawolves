#include "quest_file_reader/quest_texts.hpp"

#include <catch2/catch.hpp>

using storm::QuestTexts;

namespace
{
bool Is(const QuestTexts::Text *text, const char *expected)
{
    return text && text->text == expected;
}
} // namespace

// Invented quest books, one per format.
TEST_CASE("quest_texts")
{
    QuestTexts texts;
    const auto tagged = texts.Add("Tagged.txt", "#QUEST\tTreasure\nThe treasure\n"
                                                "#TEXT\t1\nFound a map of @<sIsland>.\n"
                                                "#TEXT\t2\nDug it up.\n");
    CHECK(tagged.empty());
    CHECK(Is(texts.Title("Treasure"), "The treasure"));
    CHECK(Is(texts.Record("Treasure", "1"), "Found a map of @<sIsland>."));
    CHECK(Is(texts.Record("treasure", "2"), "Dug it up.")); // ids compare without case
    CHECK(!texts.Title("Treasure")->templated);             // the tagged format has no templates

    const auto blocks = texts.Add("Blocks.txt", "Hunt\r\n{\r\nThe hunt\r\n}\r\n\r\n"
                                                "Hunt.0.1\r\n{\r\nTrack the $character(beast).\r\n}\r\n"
                                                "Hunt.0.1_CTA {Track it}\r\n");
    CHECK(blocks.empty());
    CHECK(Is(texts.Title("Hunt"), "The hunt"));
    CHECK((texts.Title("Hunt")->templated && texts.Record("Hunt", "0.1")->templated)); // blocks are templates
    CHECK(Is(texts.Record("Hunt", "0.1"), "Track the $character(beast)."));            // a text id may hold dots
    CHECK(Is(texts.Record("Hunt", "0.1_CTA"), "Track it"));
    CHECK(texts.Record("Hunt", "2") == nullptr); // an absent record is no text
    CHECK(texts.Title("Missing") == nullptr);

    // Problems carry the file and the line; the first text of an id stays.
    const auto bad = texts.Add("Bad.txt", "Hunt {Again}\nstray\nWreck {The wreck}\nWreck.1\n{never closed\n");
    REQUIRE(bad.size() == 3);
    CHECK(bad[0] == "Bad.txt line 2: text outside a block");
    CHECK(bad[1] == "Bad.txt line 5: block not closed");
    CHECK(bad[2] == "Bad.txt line 1: \"Hunt\" is already in Blocks.txt line 1");
    CHECK(Is(texts.Title("Hunt"), "The hunt"));
    CHECK(Is(texts.Title("Wreck"), "The wreck"));
    const auto badTagged = texts.Add("BadTagged.txt", "#TEXT 1 orphan\n#QUEST\n#NOTE x y\n");
    REQUIRE(badTagged.size() == 3);
    CHECK(badTagged[0] == "BadTagged.txt line 1: text \"1\" before any quest");
    CHECK(badTagged[1] == "BadTagged.txt line 2: #QUEST without an id");
}
