// A text of a model (geometry/src/text_surface.hpp) with a font of 10x20 px letters, written here.
#include "text_surface.hpp"

#include <catch2/catch.hpp>

#include <algorithm>

using namespace storm;
using scene_data::TextLocator;

namespace
{
render::LaidOutText Letters(std::string_view text)
{
    render::LaidOutText line{{}, float(text.size()) * 10.0f, 20.0f};
    for (size_t i = 0; i < text.size(); ++i)
        if (text[i] != ' ')
            line.glyphs.push_back({float(i) * 10.0f, 0.0f, float(i + 1) * 10.0f, 20.0f, 0.0f, 0.0f, 1.0f, 1.0f});
    return line;
}

TextLocator Board()
{
    TextLocator locator;
    locator.texture_width = 408;
    locator.texture_height = 108;
    return locator;
}

struct Bounds
{
    float x1, y1, x2, y2;
};
Bounds BoundsOf(const std::vector<render::GlyphQuad> &glyphs)
{
    REQUIRE_FALSE(glyphs.empty());
    Bounds b{1e9f, 1e9f, -1e9f, -1e9f};
    for (const auto &g : glyphs)
        b = {std::min(b.x1, g.x1), std::min(b.y1, g.y1), std::max(b.x2, g.x2), std::max(b.y2, g.y2)};
    return b;
}
} // namespace

TEST_CASE("a fitted text fills the board, enlarged or shrunk, and stands in its middle")
{
    const Bounds shorter = BoundsOf(geometry::SetText("abcd", Board(), Letters)); // as high as the board's inside
    CHECK(shorter.y1 == Approx(4.0f));
    CHECK(shorter.y2 == Approx(104.0f));
    CHECK(shorter.x1 == Approx(104.0f));
    CHECK(shorter.x2 == Approx(304.0f));
    const Bounds longer = BoundsOf(geometry::SetText(std::string(80, 'a'), Board(), Letters)); // as wide
    CHECK(longer.x1 == Approx(4.0f));
    CHECK(longer.x2 == Approx(404.0f));
    CHECK(longer.y1 == Approx(49.0f));
    CHECK(longer.y2 == Approx(59.0f));

    TextLocator plain = Board();
    plain.fit = false;
    plain.align = TextLocator::Align::Left;
    CHECK(BoundsOf(geometry::SetText("abcd", plain, Letters)).x2 == Approx(40.0f));
    plain.align = TextLocator::Align::Right;
    CHECK(BoundsOf(geometry::SetText("abcd", plain, Letters)).x2 == Approx(408.0f));
}

TEST_CASE("a text too low on one line is broken where its longer half is shortest")
{
    TextLocator board = Board();
    const std::string name = "aaa bbbbbbbbbb cccccccccc ddd"; // 29 letters: one line is 27.6 texels high
    CHECK(BoundsOf(geometry::SetText(name, board, Letters)).y2 < 70.0f);
    board.wrap_min_line_height = 0.4f;
    const auto glyphs = geometry::SetText(name, board, Letters);
    const Bounds two = BoundsOf(glyphs);
    CHECK(two.y2 - two.y1 == Approx(100.0f)); // two lines of 14 letters, as high as the board's inside
    CHECK(two.x2 - two.x1 == Approx(350.0f));
    // One word cannot be broken; a text high enough is not.
    CHECK(BoundsOf(geometry::SetText(std::string(29, 'a'), board, Letters)).y2 < 70.0f);
    const Bounds one = BoundsOf(geometry::SetText("ab cd", board, Letters));
    CHECK(one.x2 - one.x1 == Approx(250.0f));
}

TEST_CASE("the letters cover their place and stand out or lie sunk")
{
    const geometry::Coverage solid{4, 4, std::vector<float>(16, 1.0f)};
    const auto coverage = geometry::DrawGlyphs({{8.0f, 8.0f, 24.0f, 24.0f, 0.0f, 0.0f, 1.0f, 1.0f}}, solid, 32, 32);
    const auto at = [](const auto &image, uint32_t x, uint32_t y) { return &image.rgba[(size_t(y) * 32 + x) * 4]; };
    CHECK(coverage.values[16 * 32 + 16] == Approx(1.0f));
    CHECK(coverage.values[16 * 32 + 4] == 0.0f);

    const auto colour = geometry::TextColour(coverage, 0x80102030);
    CHECK(at(colour, 16, 16)[0] == 0x10);
    CHECK(at(colour, 16, 16)[2] == 0x30);
    CHECK(at(colour, 16, 16)[3] == 0x80);
    CHECK(at(colour, 4, 16)[3] == 0);
    CHECK(at(colour, 4, 16)[0] == 0x10); // no other colour bleeds into the letters' edges

    TextLocator text;
    text.relief = TextLocator::Relief::Raised;
    const auto raised = geometry::TextNormals(coverage, text);
    CHECK(at(raised, 16, 16)[0] == 128);
    CHECK(at(raised, 8, 16)[0] < 100); // the left edge leans left, the right one right
    CHECK(at(raised, 23, 16)[0] > 156);
    CHECK(at(raised, 16, 8)[1] < 100); // the upper one up
    text.relief = TextLocator::Relief::Engraved;
    CHECK(at(geometry::TextNormals(coverage, text), 8, 16)[0] > 156);
}

TEST_CASE("a paint is shaded by the board's own grain and laid on by its alpha")
{
    render::TextureImage board{3, 1, {72, 72, 72, 255, 36, 36, 36, 255, 200, 100, 50, 0}};
    geometry::PaintDecor(board, {100, 50, 200});
    CHECK(board.rgba == std::vector<uint8_t>{100, 50, 200, 255, 50, 25, 100, 255, 200, 100, 50, 255});
}
