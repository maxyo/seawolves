#pragma once

// The glyph entries of a fonts.ini section written as repeated `char = <glyph>,x,y,w,h` (Caribbean Legend), with two
// more numbers, the kerning on the left and on the right, in a section that has the `Kerning` key. <glyph> is one
// UTF-8 character, `com` for the comma, `equ` for `=`, or a letter followed by `_`.

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace storm::font
{
struct GlyphEntry
{
    char32_t codepoint = 0;
    int32_t x = 0, y = 0, width = 0, height = 0;
    int32_t kern_left = 0, kern_right = 0;
};

// Throws std::invalid_argument naming what is wrong.
GlyphEntry ParseGlyphEntry(std::string_view value, bool kerning);

// Where a character's glyph lies in the font's texture: the centres of its corner texels, 0…1 of the texture.
struct GlyphBox
{
    char character = 0;
    float left = 0, top = 0, right = 0, bottom = 0;
};
// The texture's rows [first, last) that hold the glyphs, in whole blocks of a compressed texture.
struct Rows
{
    uint32_t first = 0, last = 0;
};
Rows GlyphRows(std::span<const GlyphBox> glyphs, uint32_t height);
// The characters whose glyph has no texel to see; `alpha` is the alpha of those rows of a texture this wide and high.
std::string BlankGlyphs(std::span<const GlyphBox> glyphs, std::span<const uint8_t> alpha, Rows rows, uint32_t width,
                        uint32_t height);

// A sign of a sheet's row of square cells: its columns there (0…1 of the sheet) and its width beside the cell's height,
// the room at its sides with it.
struct SignCell
{
    float u1 = 0, u2 = 0, width = 0;
};
// The signs of an RGBA sheet by what their alpha shows; a cell with nothing in it keeps its whole width.
std::vector<SignCell> SignCells(std::span<const uint8_t> rgba, uint32_t width, uint32_t height);
} // namespace storm::font
