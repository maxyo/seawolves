// ParseAmount, ParseDecimal (numbers.h): no screen or text library behind it, the script checks read amounts by it too.
#include "numbers.h"

#include <climits>

namespace storm::ui
{

namespace
{

bool Digit(char c)
{
    return c >= '0' && c <= '9';
}

// The length of one space at `at`: a space, a no-break space or a narrow no-break space in UTF-8; 0 none.
size_t Space(std::string_view text, size_t at)
{
    if (text.compare(at, 1, " ") == 0)
        return 1;
    if (text.compare(at, 2, "\xC2\xA0") == 0)
        return 2;
    if (text.compare(at, 3, "\xE2\x80\xAF") == 0)
        return 3;
    return 0;
}

// The length of a thousands separator at `at`, 0 when there is none: a run of spaces (Caribbean Legend writes two
// narrow no-break spaces).
size_t Separator(std::string_view text, size_t at)
{
    size_t length = 0;
    while (const size_t one = Space(text, at + length))
        length += one;
    return length;
}

} // namespace

std::optional<int> ParseAmount(std::string_view text)
{
    size_t at = 0;
    while (at < text.size() && !Digit(text[at]))
        ++at;
    if (at == text.size())
        return std::nullopt;
    const bool negative = at > 0 && text[at - 1] == '-';
    long long value = 0;
    const auto take = [&](size_t count) {
        for (size_t end = at + count; at < end; ++at)
        {
            value = value * 10 + (text[at] - '0');
            if (value > INT_MAX)
                return false;
        }
        return true;
    };
    size_t run = at;
    while (run < text.size() && Digit(text[run]))
        ++run;
    if (!take(run - at))
        return std::nullopt;
    for (size_t gap; at < text.size() && (gap = Separator(text, at)) != 0;)
    {
        const size_t group = at + gap;
        if (group + 3 > text.size() || !Digit(text[group]) || !Digit(text[group + 1]) || !Digit(text[group + 2]) ||
            (group + 3 < text.size() && Digit(text[group + 3])))
            break;
        at = group;
        if (!take(3))
            return std::nullopt;
    }
    return static_cast<int>(negative ? -value : value);
}

std::optional<double> ParseDecimal(std::string_view text)
{
    // The length of what is not the number's at `at`: a space of the game's or a line break; 0 none.
    const auto blank = [text](size_t at) -> size_t {
        const char c = text[at];
        return c == '\t' || c == '\r' || c == '\n' ? 1 : Space(text, at);
    };
    size_t from = 0;
    while (from < text.size() && blank(from) != 0)
        from += blank(from);
    size_t end = from;
    while (end < text.size() && blank(end) == 0)
        ++end;
    for (size_t at = end; at < text.size(); at += blank(at))
        if (blank(at) == 0)
            return std::nullopt;
    return ParseNumber<double>(text.substr(from, end - from));
}

std::string Decimal(const std::string &text, const std::string &language)
{
    if (language == "english")
        return text;
    std::string out = text;
    for (size_t i = 1; i + 1 < out.size(); ++i)
        if (out[i] == '.' && out[i - 1] >= '0' && out[i - 1] <= '9' && out[i + 1] >= '0' && out[i + 1] <= '9')
            out[i] = ',';
    return out;
}

} // namespace storm::ui
