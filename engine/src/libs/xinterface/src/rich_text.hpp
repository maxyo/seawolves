#pragma once

// The rich-text markup of Caribbean Legend's interface texts:
//   [color=a,r,g,b] [font=NAME] [scale=1.2] [voffset=4] ... with closing tags [/color] [/font] [/scale] [/voffset]
//   [icon:group=G,pic=P,width=W,height=H,voffset=V,layer=back|inline,color=a,r,g,b]
//   \n, a line break in the text, or a line break escape `\n`
// A tag the markup does not know is reported and dropped; a `[` that starts no tag is text.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace storm::xi
{
struct RichStyle
{
    uint32_t color = 0xFFFFFFFF; // ARGB; the default is the node's colour
    bool color_set = false;
    std::string font;           // empty: the node's font
    std::optional<float> scale; // a [scale=] replaces the node's font scale; unset: the node's
    int32_t voffset = 0;
};

struct RichText
{
    std::string text;
    RichStyle style;
};

struct RichIcon
{
    std::string group;
    std::string picture;
    int32_t width = 0;
    int32_t height = 0;
    int32_t voffset = 0;
    bool back = false;           // layer=back: drawn behind the text, takes no room on the line
    uint32_t color = 0xFF808080; // pictures are drawn at twice their colour: this one leaves them as they are
};

struct RichLineBreak
{
};

using RichItem = std::variant<RichText, RichIcon, RichLineBreak>;

// `report` receives every tag that is dropped
std::vector<RichItem> ParseRichText(std::string_view text, const std::function<void(std::string_view)> &report);

// What the layout needs to know about the fonts (the node knows them).
struct RichMeasure
{
    std::function<float(std::string_view, const RichStyle &)> width;
    std::function<float(const RichStyle &)> height; // of a line of that style's glyphs
};

// A piece of a laid-out line: text of item `item` (a part of it, once wrapped) or the whole icon `item`.
struct RichPiece
{
    size_t item = 0;
    std::string text;
    float x = 0, width = 0;
};

struct RichLine
{
    std::vector<RichPiece> pieces;
    float width = 0, height = 0;
    bool grown = false; // higher than the line space
};

// Lines of at most `max_width` (wrapped between words; a longer word gets a line of its own). Every line is
// `line_space` high; with `adaptive`, a line grows by how much its glyphs are higher than the base style's, and to
// the height of an inline icon; the voffset of either is room above it.
std::vector<RichLine> LayoutRichText(const std::vector<RichItem> &items, float max_width, const RichMeasure &measure,
                                     float line_space, bool adaptive);

// The top of an icon on a line whose top is `line_top`: it stands on the line's bottom, lifted by its voffset (as the
// newer game's engine places them; its texts lift a back icon onto the line above with it).
inline float RichIconTop(const RichLine &line, const RichIcon &icon, float line_top)
{
    return line_top + line.height - static_cast<float>(icon.height) - static_cast<float>(icon.voffset);
}

// The top of a run whose glyphs are `glyphs` high. Text stands on the line's bottom, lifted by its voffset; anchored to
// the top it hangs from the line's top, lowered by it, except on a line that grew for something higher.
inline float RichTextTop(const RichLine &line, const RichStyle &style, float glyphs, bool anchor_top, float line_top)
{
    const float voffset = static_cast<float>(style.voffset);
    return anchor_top && !line.grown ? line_top + voffset : line_top + line.height - voffset - glyphs;
}

// The first line shown of a text higher than the `height` of its rectangle, at the scroll position 0..1: it scrolls by
// whole lines, as many of the average height as fit being a page.
size_t RichFirstLine(const std::vector<RichLine> &lines, float height, float scroll);

// The widest line, in pixels: `width(text, style)` measures one run (the caller knows the fonts).
int32_t RichTextWidth(const std::vector<RichItem> &items,
                      const std::function<int32_t(std::string_view, const RichStyle &)> &width);

// The text as the touch interface's model carries it: the runs without their styles, a break as a line feed, no icons
// (RichMarks names them).
std::string RichPlainText(const std::vector<RichItem> &items);

// The lines of that plain text which are heads, by number from 0 between commas: all their words larger than the
// node's (`scale`, its font scale) or in a bold face. "" without any.
std::string RichHeadLines(const std::vector<RichItem> &items, float scale);

// The icons of that plain text as "line:picture" between commas, lines from 0. An icon behind the text lifted by more
// than half its height marks the line above the one it is written on. "" without any.
std::string RichMarks(const std::vector<RichItem> &items);

// A laid out line of a formatted text added to the model's text: a line the game ends with a line break keeps it
// ('\n'), the lines of a paragraph join with a space, a line of only '~' is the game's paragraph mark (an empty line);
// `broken` carries whether the text so far ended a line (a text ending in a mark ends in a line break).
void AppendTextLine(std::string &text, bool &broken, std::string_view line);
} // namespace storm::xi
