#include "font_glyphs.hpp"

#include "utf8.h"

#include <algorithm>
#include <charconv>
#include <stdexcept>
#include <string>

namespace storm::font
{
namespace
{
char32_t GlyphCodepoint(std::string_view symbol)
{
    if (symbol == "com")
        return ',';
    if (symbol == "equ")
        return '=';
    if (symbol.size() == 2 && symbol[1] == '_')
        return static_cast<unsigned char>(symbol[0]);
    const std::string text(symbol);
    if (!text.empty() && static_cast<size_t>(utf8::u8_inc(text.c_str())) == text.size())
        if (const int codepoint = utf8::Utf8ToCodepoint(text.c_str()); codepoint > 0)
            return static_cast<char32_t>(codepoint);
    throw std::invalid_argument("glyph '" + text + "' is not one character, com, equ or <letter>_");
}
} // namespace

GlyphEntry ParseGlyphEntry(std::string_view value, bool kerning)
{
    const size_t comma = value.find(',');
    if (comma == std::string_view::npos)
        throw std::invalid_argument("no numbers after the glyph");
    GlyphEntry glyph;
    glyph.codepoint = GlyphCodepoint(value.substr(0, comma));
    int32_t *numbers[] = {&glyph.x, &glyph.y, &glyph.width, &glyph.height, &glyph.kern_left, &glyph.kern_right};
    const size_t count = kerning ? 6 : 4;
    std::string_view rest = value.substr(comma + 1);
    for (size_t i = 0; i < count; ++i)
    {
        while (!rest.empty() && rest.front() == ' ')
            rest.remove_prefix(1);
        const auto [end, error] = std::from_chars(rest.data(), rest.data() + rest.size(), *numbers[i]);
        if (error != std::errc{})
            throw std::invalid_argument("number " + std::to_string(i + 1) + " is missing or not a number");
        rest.remove_prefix(static_cast<size_t>(end - rest.data()));
        while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t' || rest.front() == '\r'))
            rest.remove_prefix(1);
        if (i + 1 < count)
        {
            if (rest.empty() || rest.front() != ',')
                throw std::invalid_argument(std::to_string(count) + " numbers expected, found " +
                                            std::to_string(i + 1));
            rest.remove_prefix(1);
        }
    }
    if (!rest.empty())
        throw std::invalid_argument("more than " + std::to_string(count) + " numbers");
    if (glyph.width <= 0 || glyph.height <= 0)
        throw std::invalid_argument("the glyph's size is not positive");
    return glyph;
}

namespace
{
uint32_t Texel(float at, uint32_t size)
{
    return static_cast<uint32_t>(std::clamp(at * static_cast<float>(size), 0.0f, static_cast<float>(size - 1)));
}
} // namespace

Rows GlyphRows(std::span<const GlyphBox> glyphs, uint32_t height)
{
    Rows rows{height, 0};
    for (const GlyphBox &glyph : glyphs)
    {
        rows.first = std::min(rows.first, Texel(glyph.top, height) / 4 * 4);
        rows.last = std::max(rows.last, std::min(height, (Texel(glyph.bottom, height) / 4 + 1) * 4));
    }
    return rows;
}

std::string BlankGlyphs(std::span<const GlyphBox> glyphs, std::span<const uint8_t> alpha, Rows rows, uint32_t width,
                        uint32_t height)
{
    std::string blank;
    for (const GlyphBox &glyph : glyphs)
    {
        const uint32_t left = Texel(glyph.left, width), right = Texel(glyph.right, width);
        bool seen = false;
        for (uint32_t y = Texel(glyph.top, height); !seen && y <= Texel(glyph.bottom, height); ++y)
        {
            const auto row = alpha.subspan(size_t(y - rows.first) * width, width);
            seen = std::ranges::any_of(row.subspan(left, right - left + 1), [](uint8_t a) { return a != 0; });
        }
        if (!seen)
            blank += glyph.character;
    }
    return blank;
}

std::vector<SignCell> SignCells(std::span<const uint8_t> rgba, uint32_t width, uint32_t height)
{
    const uint32_t room = std::max(height / 16, 1u);
    std::vector<SignCell> cells;
    for (uint32_t start = 0; start + height <= width; start += height)
    {
        const auto shown = [&](uint32_t column) {
            for (uint32_t y = 0; y < height; ++y)
                if (rgba[(size_t(y) * width + start + column) * 4 + 3] > 127)
                    return true;
            return false;
        };
        uint32_t left = 0, right = height;
        while (left < height && !shown(left))
            ++left;
        while (right > left && !shown(right - 1))
            --right;
        if (left == right)
            left = 0, right = height;
        left -= std::min(left, room);
        right = std::min(right + room, height);
        cells.push_back({static_cast<float>(start + left) / static_cast<float>(width),
                         static_cast<float>(start + right) / static_cast<float>(width),
                         static_cast<float>(right - left) / static_cast<float>(height)});
    }
    return cells;
}
} // namespace storm::font
