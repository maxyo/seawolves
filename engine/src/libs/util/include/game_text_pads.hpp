// The characters a game's texts hold for room and not to be read: its own font has a glyph for them and draws it as
// nothing (Caribbean Legend's '~', which keeps the space at the end of a line and indents a paragraph). The renderer
// finds them in the game's font as it loads it; the touch interface, which draws the game's texts with fonts of its
// own, takes them out where such a text comes in. Game thread only.
#pragma once

#include <string>
#include <utility>

namespace storm::game_text
{
namespace detail
{
inline std::string pads;
}

// The pads of the running game's font (printable ASCII); none for a game whose font draws every character it has.
inline void SetPads(std::string characters)
{
    detail::pads = std::move(characters);
}

// The text as the game's font shows it: a run of pads and spaces is one space, and nothing at either end of a line or
// of a table's column (a tab). Spaces beside no pad stay as they are.
inline void Unpad(std::string &text)
{
    const std::string &pads = detail::pads;
    if (pads.empty() || text.find_first_of(pads) == std::string::npos)
        return;
    const auto edge = [](char c) { return c == '\n' || c == '\r' || c == '\t'; };
    const auto pad = [&](char c) { return pads.find(c) != std::string::npos; };
    std::string out;
    for (size_t at = 0; at < text.size();)
    {
        bool padded = false;
        size_t end = at;
        for (; end < text.size() && (text[end] == ' ' || pad(text[end])); ++end)
            padded |= text[end] != ' ';
        if (!padded)
            out.append(text, at, end - at);
        else if (!out.empty() && !edge(out.back()) && end < text.size() && !edge(text[end]))
            out += ' ';
        if (end < text.size())
            out += text[end++];
        at = end;
    }
    text = std::move(out);
}
inline std::string Unpadded(std::string text)
{
    Unpad(text);
    return text;
}
} // namespace storm::game_text
