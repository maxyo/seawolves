#include "font_glyphs.hpp"

#include <stdexcept>

#include <catch2/catch.hpp>

using storm::font::GlyphBox;
using storm::font::ParseGlyphEntry;

TEST_CASE("font_glyphs.entries")
{
    const auto a = ParseGlyphEntry("A,16,0,14,75", false);
    CHECK(a.codepoint == U'A');
    CHECK((a.x == 16 && a.y == 0 && a.width == 14 && a.height == 75));
    CHECK((a.kern_left == 0 && a.kern_right == 0));
    CHECK(ParseGlyphEntry("com,309,0,14,75", false).codepoint == U',');
    CHECK(ParseGlyphEntry("equ,1,2,3,4", false).codepoint == U'=');
    CHECK(ParseGlyphEntry("q_,1,2,3,4", false).codepoint == U'q');
    CHECK(ParseGlyphEntry("\xE2\x93\xAA,128,192,64,64", false).codepoint == U'⓪'); // circled zero, past 0x2070
    CHECK(ParseGlyphEntry("\",34, 0, 19, 75", false).codepoint == U'"');

    const auto kerned = ParseGlyphEntry("!,47,0,17,75,2,4", true);
    CHECK((kerned.kern_left == 2 && kerned.kern_right == 4));
}

TEST_CASE("font_glyphs.errors")
{
    CHECK_THROWS_AS(ParseGlyphEntry("A,1,2,3", false), std::invalid_argument);
    CHECK_THROWS_AS(ParseGlyphEntry("A,1,2,3,4,5,6", false), std::invalid_argument); // kerning numbers without Kerning
    CHECK_THROWS_AS(ParseGlyphEntry("A,1,2,3,4", true), std::invalid_argument);
    CHECK_THROWS_AS(ParseGlyphEntry("AB,1,2,3,4", false), std::invalid_argument);
    CHECK_THROWS_AS(ParseGlyphEntry("A,1,x,3,4", false), std::invalid_argument);
    CHECK_THROWS_AS(ParseGlyphEntry("A,1,2,0,4", false), std::invalid_argument);
    CHECK_THROWS_AS(ParseGlyphEntry("A", false), std::invalid_argument);
}

// A texture of 16x12 texels: 'a' on rows 4-7 with one faint texel, 'b' beside it with none, 'c' two texels wide.
TEST_CASE("font_glyphs.blank")
{
    constexpr uint32_t kWidth = 16, kHeight = 12;
    const auto box = [](char character, int x, int y, int w, int h) {
        return GlyphBox{character, (float(x) + .5f) / kWidth, (float(y) + .5f) / kHeight, (float(x + w) - .5f) / kWidth,
                        (float(y + h) - .5f) / kHeight};
    };
    const std::vector<GlyphBox> glyphs{box('a', 0, 4, 4, 4), box('b', 4, 4, 4, 4), box('c', 8, 5, 2, 2)};
    const storm::font::Rows rows = storm::font::GlyphRows(glyphs, kHeight);
    CHECK((rows.first == 4 && rows.last == 8));
    std::vector<uint8_t> alpha(kWidth * (rows.last - rows.first));
    alpha[3 * kWidth + 3] = 1;                 // the last texel of 'a'
    alpha[8] = alpha[7 + 2] = alpha[10] = 255; // around 'b' and 'c', in neither
    CHECK(storm::font::BlankGlyphs(glyphs, alpha, rows, kWidth, kHeight) == "bc");
    alpha[kWidth + 9] = 255;
    CHECK(storm::font::BlankGlyphs(glyphs, alpha, rows, kWidth, kHeight) == "b");
}

// Three cells of 16x16: a narrow sign, one that fills its cell, an empty one.
TEST_CASE("font_glyphs.signs")
{
    constexpr uint32_t kSide = 16, kWidth = 3 * kSide;
    std::vector<uint8_t> rgba(kWidth * kSide * 4);
    const auto dot = [&](uint32_t x, uint32_t y) { rgba[(y * kWidth + x) * 4 + 3] = 255; };
    dot(6, 3), dot(9, 12);
    dot(kSide, 0), dot(2 * kSide - 1, 15);
    const auto cells = storm::font::SignCells(rgba, kWidth, kSide);
    REQUIRE(cells.size() == 3);
    CHECK(cells[0].u1 == Approx(5.0 / kWidth));
    CHECK(cells[0].u2 == Approx(11.0 / kWidth));
    CHECK(cells[0].width == Approx(6.0 / kSide));
    CHECK((cells[1].u1 == Approx(1.0 / 3) && cells[1].u2 == Approx(2.0 / 3) && cells[1].width == Approx(1)));
    CHECK(cells[2].width == Approx(1));
}
