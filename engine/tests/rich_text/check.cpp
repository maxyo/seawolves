#include "rich_text.hpp"

#include <catch2/catch.hpp>

using namespace storm::xi;

namespace
{
std::vector<RichItem> Parse(std::string_view text, std::vector<std::string> *dropped = nullptr)
{
    return ParseRichText(text, [&](std::string_view tag) {
        if (dropped)
            dropped->emplace_back(tag);
    });
}

const RichText &TextAt(const std::vector<RichItem> &items, size_t i)
{
    return std::get<RichText>(items.at(i));
}
} // namespace

TEST_CASE("rich_text.styles")
{
    const auto items = Parse("a[color=255,10,20,30]b[scale=1.5][font=BOLD]c[/font][/scale]d[/color]e");
    REQUIRE(items.size() == 5);
    CHECK(TextAt(items, 0).text == "a");
    CHECK_FALSE(TextAt(items, 0).style.color_set);
    CHECK(TextAt(items, 1).style.color == 0xFF0A141E);
    CHECK(TextAt(items, 2).style.font == "BOLD");
    CHECK(TextAt(items, 2).style.scale == 1.5f);
    CHECK(TextAt(items, 2).style.color == 0xFF0A141E); // styles nest
    CHECK(TextAt(items, 3).style.font.empty());
    CHECK_FALSE(TextAt(items, 3).style.scale); // the node's
    CHECK(TextAt(items, 3).style.color_set);
    CHECK_FALSE(TextAt(items, 4).style.color_set);

    const auto spaced = Parse("[color=128, 1, 2, 3]x[voffset=-4]y[/voffset][voffset=6]z");
    CHECK(TextAt(spaced, 0).style.color == 0x80010203);
    CHECK(TextAt(spaced, 1).style.voffset == 0); // a negative offset is none
    CHECK(TextAt(spaced, 2).style.voffset == 6);
}

TEST_CASE("rich_text.icons_breaks_and_plain_brackets")
{
    std::vector<std::string> dropped;
    const auto items =
        Parse("A[icon:group=G\\_X,pic=P,width=20,height=10,voffset=3,layer=back][icon:group=N,pic=Q,width="
              "8,height=8,color=255,1,2,3]\\nB\r\n   C\n\rD[b]E[Pay 4 pesos]F [x",
              &dropped);
    REQUIRE(items.size() == 11);
    const auto &back = std::get<RichIcon>(items[1]);
    CHECK(back.group == "G\\_X");
    CHECK(back.picture == "P");
    CHECK((back.width == 20 && back.height == 10 && back.voffset == 3 && back.back));
    const auto &inline_icon = std::get<RichIcon>(items[2]);
    CHECK_FALSE(inline_icon.back);
    CHECK(inline_icon.color == 0xFF010203);
    CHECK(back.color == 0xFF808080); // a picture without a colour is drawn as it is
    CHECK(std::holds_alternative<RichLineBreak>(items[3]));
    CHECK(TextAt(items, 4).text == "B");
    CHECK(std::holds_alternative<RichLineBreak>(items[5])); // CR LF is one break, the indent after it is dropped
    CHECK(TextAt(items, 6).text == "C");
    CHECK(std::holds_alternative<RichLineBreak>(items[7])); // so is LF CR
    CHECK(TextAt(items, 8).text == "D");
    CHECK(TextAt(items, 9).text == "E");
    CHECK(TextAt(items, 10).text == "F [x"); // a `[` that opens no tag is text
    CHECK(dropped == std::vector<std::string>{"[b]", "[Pay 4 pesos]"});
    CHECK(TextAt(Parse("a[]b[=c]"), 0).text == "a[]b[=c]"); // no tag without a name
}

TEST_CASE("rich_text.width")
{
    // one pixel per byte, times the scale
    const auto width = [](std::string_view text, const RichStyle &style) {
        return static_cast<int32_t>(text.size() * style.scale.value_or(1.0f));
    };
    CHECK(RichTextWidth(Parse("abcd"), width) == 4);
    CHECK(RichTextWidth(Parse("ab[scale=2]cd[/scale]\nabcdefg"), width) == 7);
    CHECK(RichTextWidth(Parse("ab[scale=2]cd[/scale]\nabcde"), width) == 6);
    CHECK(RichTextWidth(Parse("a[icon:group=G,pic=P,width=10,height=4]b"), width) == 12);
    CHECK(RichTextWidth(Parse("a[icon:group=G,pic=P,width=10,height=4,layer=back]b"), width) == 2);
}

TEST_CASE("rich_text.layout")
{
    // one pixel per byte times the scale; glyphs 10 px high times the scale
    const RichMeasure measure{
        [](std::string_view text, const RichStyle &style) { return text.size() * style.scale.value_or(1.0f); },
        [](const RichStyle &style) { return 10.0f * style.scale.value_or(1.0f); }};
    const auto lines = LayoutRichText(Parse("one two three four"), 9.0f, measure, 12.0f, false);
    REQUIRE(lines.size() == 3);
    CHECK(lines[0].pieces.at(0).text == "one two");
    CHECK(lines[1].pieces.at(0).text == "three");
    CHECK(lines[2].pieces.at(0).text == "four");
    CHECK(lines[1].height == 12.0f);

    const auto wide = LayoutRichText(Parse("abcdefghijkl x"), 5.0f, measure, 12.0f, false);
    REQUIRE(wide.size() == 2); // a word longer than the line keeps a line of its own
    CHECK(wide[0].pieces.at(0).text == "abcdefghijkl");

    // styles and icons keep their x; a break starts a line
    const auto mixed = LayoutRichText(Parse("ab[scale=2]cd[/scale][icon:group=G,pic=P,width=5,height=30]\ne"), 100.0f,
                                      measure, 12.0f, true);
    REQUIRE(mixed.size() == 2);
    CHECK(mixed[0].pieces.size() == 3);
    CHECK(mixed[0].pieces[1].x == 2.0f);
    CHECK(mixed[0].pieces[2].x == 6.0f);
    CHECK(mixed[0].width == 11.0f);
    CHECK(mixed[0].height == 30.0f); // adaptive: the icon's height
    CHECK(mixed[1].height == 12.0f);

    const auto big = LayoutRichText(Parse("[scale=2]x[/scale]"), 100.0f, measure, 12.0f, true);
    CHECK(big[0].height == 22.0f); // larger glyphs: line space plus the difference
    CHECK(LayoutRichText(Parse("[scale=2]x[/scale]"), 100.0f, measure, 12.0f, false)[0].height == 12.0f);
    const auto small = LayoutRichText(Parse("[scale=0.5]x[/scale]"), 100.0f, measure, 12.0f, true);
    CHECK(small[0].height == 12.0f);
    CHECK_FALSE(small[0].grown);
    // a voffset is room above what it lifts
    CHECK(LayoutRichText(Parse("[voffset=4]x[/voffset]"), 100.0f, measure, 12.0f, true)[0].height == 16.0f);
    CHECK(LayoutRichText(Parse("[scale=0.5][voffset=4]x[/voffset][/scale]"), 100.0f, measure, 12.0f, true)[0].height ==
          16.0f);
    CHECK(LayoutRichText(Parse("[icon:group=G,pic=P,width=5,height=20,voffset=3]"), 100.0f, measure, 12.0f, true)[0]
              .height == 23.0f);
    // an icon behind the text takes no room
    const auto back =
        LayoutRichText(Parse("ab[icon:group=G,pic=P,width=5,height=50,layer=back]"), 100.0f, measure, 12.0f, true);
    CHECK(back[0].height == 12.0f);
    CHECK(back[0].width == 2.0f);
}

TEST_CASE("rich_text.anchor")
{
    RichLine line;
    line.height = 24.0f;
    RichStyle key;
    key.voffset = 8;
    // a key's glyphs, higher than the words beside them, are lifted; they do not hang below the line
    CHECK(RichTextTop(line, RichStyle{}, 18.0f, false, 100.0f) == 106.0f);
    CHECK(RichTextTop(line, key, 21.0f, false, 100.0f) == 95.0f);
    CHECK(RichTextTop(line, RichStyle{}, 18.0f, true, 100.0f) == 100.0f);
    CHECK(RichTextTop(line, key, 10.0f, true, 100.0f) == 108.0f);
    line.grown = true;
    CHECK(RichTextTop(line, RichStyle{}, 18.0f, true, 100.0f) == 106.0f);
}

TEST_CASE("rich_text.scroll")
{
    std::vector<RichLine> lines(10);
    for (auto &line : lines)
        line.height = 20.0f;
    CHECK(RichFirstLine(lines, 200.0f, 1.0f) == 0); // it fits
    CHECK(RichFirstLine(lines, 90.0f, 0.0f) == 0);  // a text that does not fit starts at its first line
    CHECK(RichFirstLine(lines, 90.0f, 1.0f) == 6);
    CHECK(RichFirstLine(lines, 90.0f, 0.5f) == 3);
    CHECK(RichFirstLine(lines, 5.0f, 1.0f) == 9);
    CHECK(RichFirstLine({}, 5.0f, 1.0f) == 0);
}

TEST_CASE("rich_text.plain")
{
    CHECK(RichPlainText(Parse("[color=255,1,2,3]Head[/color]\\n[scale=0.8]a [font=B]b[/font][/scale]"
                              "[icon:group=G,pic=P,width=8,height=8] c\nd[x]")) == "Head\na b c\nd");
    CHECK(RichPlainText(Parse("")).empty());
}

TEST_CASE("rich_text.heads")
{
    // a head is a line of larger words alone; larger than the node's own scale, whatever that is
    const auto text = Parse("a\n\n[font=B][scale=1.2]Head[/scale][/font] \nb [scale=1.2]c[/scale]\n[scale=0.9]d[/scale]"
                            "\n[scale=1.2]Last[/scale]");
    CHECK(RichHeadLines(text, 1.0f) == "2,5");
    CHECK(RichHeadLines(text, 1.2f).empty());
    CHECK(RichHeadLines(Parse(""), 1.0f).empty());
    // Caribbean Legend's lessons write one in a bold face, smaller than the text
    CHECK(RichHeadLines(Parse("[font=Interface_Bold][scale=0.8]Head[/scale][/font]\na [font=INTERFACE_BOLD]b[/font]\n"
                              "[font=KEYS]c[/font]"),
                        1.6f) == "0");
}

TEST_CASE("rich_text.marks")
{
    // Caribbean Legend writes an icon after the break of the line it stands on and lifts it there
    CHECK(RichMarks(Parse("Damage:\\n  x1.8\\n[icon:group=G,pic=Hull,voffset=16,width=28,height=28,layer=back]  x0.4\\n"
                          "[icon:group=G,pic=Crew,voffset=16,width=28,height=28,layer=back]")) == "1:Hull,2:Crew");
    CHECK(RichMarks(Parse("a\n[icon:group=G,pic=P,width=8,height=8] b")) == "1:P");
    CHECK(RichMarks(Parse("a\nb")).empty());
}

TEST_CASE("rich_text.lines")
{
    std::string text;
    bool broken = false;
    for (const char *line : {"Welcome!\r\n", " ~\r\n", " Turn the ship with", "the keys.\r\n", "", "~", "End"})
        AppendTextLine(text, broken, line);
    CHECK(text == "Welcome!\n\nTurn the ship with the keys.\n\nEnd");
}
