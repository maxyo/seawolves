// Paging a long text that must be read before what follows it (dialogue speech before the
// replies): the pure choice of where a page ends, given the measured lines. <ui-pages>
// (draw_elements.cpp) measures; this decides, so the rules are checked without a renderer.
#pragma once

#include "text_utf8.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace storm::ui
{

struct PageBreak
{
    size_t next = 0;    // where the following page starts (byte offset into the whole text)
    size_t display = 0; // where the visible part of this page ends
    bool more = false;  // another page follows; the reserved part (replies) stays hidden
};

// Whether a sentence ends right before `at` (a space or a newline stands there or just before it): a full stop, a
// question or exclamation mark or an ellipsis, with the closing quotes or brackets after it, and what follows does not
// go on in lower case («Ну... и что»).
inline bool SentenceEnds(const std::string &text, size_t at)
{
    size_t end = at;
    while (end > 0 && (text[end - 1] == ' ' || text[end - 1] == '\n'))
        --end;
    // Chinese and Japanese sentences end with a sign of their own and no space after it.
    for (const std::string_view mark : {"\xE3\x80\x82", "\xEF\xBC\x81", "\xEF\xBC\x9F"}) // 。！？
        if (end >= mark.size() && std::string_view(text).substr(end - mark.size(), mark.size()) == mark)
            return at >= text.size() || NextBreak(text, end - mark.size()) == end;
    if (end == at || end == 0)
        return false;
    const auto closes = [&](std::string_view mark) {
        return end >= mark.size() && std::string_view(text).substr(end - mark.size(), mark.size()) == mark;
    };
    for (bool again = true; again;)
    {
        again = false;
        for (const std::string_view mark : {"\xC2\xBB", "\xE2\x80\x9C", "\xE2\x80\x9D", "\"", "'", ")"})
            if (closes(mark))
            {
                end -= mark.size();
                again = true;
            }
    }
    if (!closes(".") && !closes("!") && !closes("?") && !closes("\xE2\x80\xA6"))
        return false;
    if (at >= text.size())
        return true;
    const auto first = static_cast<unsigned char>(text[at]);
    const auto second = static_cast<unsigned char>(at + 1 < text.size() ? text[at + 1] : 0);
    const bool latin = first >= 'a' && first <= 'z';
    const bool latin1 = first == 0xC3 && second >= 0x9F && second != 0xB7;                        // ß à … ÿ
    const bool cyrillic = (first == 0xD0 && second >= 0xB0) || (first == 0xD1 && second <= 0x9F); // а … я, ё
    return !latin && !latin1 && !cyrillic;
}

// `starts[i]` is the start of line i relative to `offset` (one entry more than there are
// lines: the end of the text), `bottoms[i]` the bottom of line i; `total` the height of
// the rest of the text. An intermediate page may fill `intermediate`; the final page has
// only `last` (the rest is reserved for the replies). The last line always goes to the
// final page, and a page ending on a newline does not show an empty line for it. A page ends with a sentence when one
// ends in its last three lines, so the next page does not begin in the middle of a thought.
inline PageBreak ChoosePage(const std::string &text, size_t offset, const std::vector<size_t> &starts,
                            const std::vector<float> &bottoms, float total, float intermediate, float last)
{
    if (total <= last || bottoms.empty())
        return {text.size(), text.size(), false};
    size_t lines = 0;
    while (lines < bottoms.size() && bottoms[lines] <= intermediate)
        ++lines;
    lines = std::max<size_t>(1, std::min(lines, bottoms.size() - 1));
    size_t end = std::min(text.size(), offset + starts[lines]);
    if (lines > 3) // a shorter page has no line to give
        for (size_t at = end; at > offset + starts[lines - 3]; --at)
            if (SentenceEnds(text, at))
            {
                end = at;
                break;
            }
    size_t display = end;
    if (display > offset && text[display - 1] == '\n')
        --display;
    return {end, display, true};
}

// Breaks `text` into lines no wider than `width` at spaces, at '\n' and where a script without spaces lets a line end
// (a word wider than the line stays alone on its line). Returns the start offset of every line plus the end.
template <typename Measure> std::vector<size_t> WrapLines(const std::string &text, float width, Measure measure)
{
    std::vector<size_t> starts;
    size_t line_start = 0;
    while (line_start < text.size())
    {
        starts.push_back(line_start);
        const size_t newline = text.find('\n', line_start);
        const size_t hard_end = newline == std::string::npos ? text.size() : newline;
        size_t fit = line_start;  // end of the longest prefix (whole words) that fits
        size_t next = line_start; // where the line after it starts: the space that broke the line belongs to neither
        size_t at = line_start;
        while (at < hard_end)
        {
            size_t word_end = text.find(' ', at);
            if (word_end == std::string::npos || word_end > hard_end)
                word_end = hard_end;
            const size_t part_end = NextBreak(std::string_view(text).substr(0, word_end), at);
            const bool spaced = part_end == word_end;
            word_end = part_end;
            if (fit != line_start && measure(text.substr(line_start, word_end - line_start)) > width)
                break;
            fit = word_end;
            at = next = word_end + (spaced ? 1 : 0);
        }
        if (fit >= hard_end)
            line_start = hard_end + (newline == std::string::npos ? 0 : 1);
        else
            line_start = next;
        if (fit >= hard_end && newline == std::string::npos)
            break;
    }
    starts.push_back(text.size());
    return starts;
}

} // namespace storm::ui
