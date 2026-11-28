#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace storm::strings
{
// The "name {text}" files of the language folders (dialogues, descriptions, Caribbean Legend's quest book): a name
// is the last line before its `{` (or the text before `{` on its line), the text runs to the first `}` and is trimmed;
// lines starting with `;` between blocks are comments. Names compare case-insensitively where they are looked up.
struct NamedText
{
    std::string name;
    std::string text;
    size_t line = 0; // of the name
};

struct NamedTextsProblem
{
    size_t line = 0;
    std::string what;
};

struct NamedTexts
{
    std::vector<NamedText> entries;
    std::vector<NamedTextsProblem> problems;
};

namespace detail
{
constexpr std::string_view kBlanks = " \t\r\n";

inline std::string_view Trimmed(std::string_view text)
{
    const size_t first = text.find_first_not_of(kBlanks);
    if (first == std::string_view::npos)
        return {};
    return text.substr(first, text.find_last_not_of(kBlanks) - first + 1);
}
} // namespace detail

inline NamedTexts ParseNamedTexts(std::string_view file)
{
    NamedTexts parsed;
    size_t line = 1; // of `at`
    size_t at = 0;
    const auto advance = [&](size_t to) {
        for (; at < to; ++at)
            line += file[at] == '\n';
    };
    while (true)
    {
        const size_t open = file.find('{', at);
        const size_t headEnd = open == std::string_view::npos ? file.size() : open;
        // the lines before the block: comments, at most one name (the last line), nothing else
        std::string_view name;
        size_t nameLine = 0;
        size_t strayLine = 0;
        while (at < headEnd)
        {
            const size_t eol = std::min(file.find('\n', at), headEnd);
            const auto text = detail::Trimmed(file.substr(at, eol - at));
            if (!text.empty() && text.front() != ';')
            {
                if (!name.empty() && strayLine == 0)
                    strayLine = nameLine;
                name = text;
                nameLine = line;
            }
            advance(eol < headEnd ? eol + 1 : eol);
        }
        if (open == std::string_view::npos)
        {
            if (!name.empty())
                parsed.problems.push_back({nameLine, "text after the last block"});
            return parsed;
        }
        if (strayLine != 0)
            parsed.problems.push_back({strayLine, "text outside a block"});
        const size_t close = file.find('}', open + 1);
        if (close == std::string_view::npos)
        {
            parsed.problems.push_back({line, "block not closed"});
            return parsed;
        }
        if (name.empty())
            parsed.problems.push_back({line, "block without a name"});
        else
        {
            const auto body = file.substr(open + 1, close - open - 1);
            const auto text = detail::Trimmed(body);
            // blanks only keep their first: `{ }` is one space, a `newline` text keeps its line break
            parsed.entries.push_back(
                {std::string(name), std::string(text.empty() ? body.substr(0, 1) : text), nameLine});
        }
        advance(close + 1);
    }
}
} // namespace storm::strings
