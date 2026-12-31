#pragma once

// What a game's own files say of it, read before its scripts are compiled: the texts its headers define and the
// language it starts in. The archive reader reads the same files out of an archive.

#include "../istring.hpp"
#include "jni_text.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace storm::game_texts
{
// The headers of PROGRAM the series' scripts name their game in, lower case: VERSION_NUMBER1 is the title,
// VERSION_NUMBER2 the version. A game with a header of another name is a row here.
inline constexpr std::array<std::string_view, 1> kTitleHeaders{"_lsc_on_off.h"};

inline bool isTitleHeader(std::string_view lowerCaseName)
{
    return std::find(kTitleHeaders.begin(), kTitleHeaders.end(), lowerCaseName) != kTitleHeaders.end();
}

// Bytes 0x80-0xFF of Windows-1251. 0: not a character of the code page.
inline constexpr uint16_t kWindows1251[128] = {
    0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021, 0x20AC, 0x2030, 0x0409, 0x2039, 0x040A,
    0x040C, 0x040B, 0x040F, 0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0,      0x2122,
    0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F, 0x00A0, 0x040E, 0x045E, 0x0408, 0x00A4, 0x0490, 0x00A6,
    0x00A7, 0x0401, 0x00A9, 0x0404, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x0407, 0x00B0, 0x00B1, 0x0406, 0x0456,
    0x0491, 0x00B5, 0x00B6, 0x00B7, 0x0451, 0x2116, 0x0454, 0x00BB, 0x0458, 0x0405, 0x0455, 0x0457, 0x0410,
    0x0411, 0x0412, 0x0413, 0x0414, 0x0415, 0x0416, 0x0417, 0x0418, 0x0419, 0x041A, 0x041B, 0x041C, 0x041D,
    0x041E, 0x041F, 0x0420, 0x0421, 0x0422, 0x0423, 0x0424, 0x0425, 0x0426, 0x0427, 0x0428, 0x0429, 0x042A,
    0x042B, 0x042C, 0x042D, 0x042E, 0x042F, 0x0430, 0x0431, 0x0432, 0x0433, 0x0434, 0x0435, 0x0436, 0x0437,
    0x0438, 0x0439, 0x043A, 0x043B, 0x043C, 0x043D, 0x043E, 0x043F, 0x0440, 0x0441, 0x0442, 0x0443, 0x0444,
    0x0445, 0x0446, 0x0447, 0x0448, 0x0449, 0x044A, 0x044B, 0x044C, 0x044D, 0x044E, 0x044F};

// Text of a game file as UTF-8: older files are Windows-1251. A byte the code page does not define becomes '?'.
inline std::string utf8(std::string text)
{
    if (jni_text::IsUtf8(text))
        return text;
    std::string out;
    for (const unsigned char c : text)
        jni_text::detail::appendUtf8(out, c < 0x80 ? c : kWindows1251[c - 0x80] ? kWindows1251[c - 0x80] : '?');
    return out;
}

inline std::string_view trimmed(std::string_view text, std::string_view spaces = " \t\r")
{
    const auto first = text.find_first_not_of(spaces);
    return first == text.npos ? std::string_view() : text.substr(first, text.find_last_not_of(spaces) - first + 1);
}

namespace detail
{
// Calls `line` with each line of `text` until it returns true.
template <typename Line> void eachLine(std::string_view text, Line line)
{
    while (!text.empty())
    {
        const auto end = text.find('\n');
        if (line(text.substr(0, end)))
            return;
        text.remove_prefix(end == text.npos ? text.size() : end + 1);
    }
}
} // namespace detail

// The quoted text of `#define <name> "<text>"` in a script, trimmed of spaces, in the file's own bytes; empty when
// there is none.
inline std::string defined(std::string_view script, std::string_view name)
{
    std::string found;
    detail::eachLine(script, [&](std::string_view line) {
        line = trimmed(line);
        if (line.substr(0, 7) != "#define")
            return false;
        line = trimmed(line.substr(7));
        if (line.substr(0, name.size()) != name)
            return false;
        line = trimmed(line.substr(name.size()));
        const auto close = line.empty() || line[0] != '"' ? line.npos : line.find('"', 1);
        if (close == line.npos)
            return false;
        found = trimmed(line.substr(1, close - 1), " ");
        return true;
    });
    return found;
}

// defaultLanguage of RESOURCE/INI/texts/language.ini in lower case ("russian"); empty when it names none.
inline std::string defaultLanguage(std::string_view ini)
{
    std::string found;
    detail::eachLine(ini, [&](std::string_view line) {
        line = trimmed(line.substr(0, line.find(';')));
        const auto equals = line.find('=');
        if (equals == line.npos || AsciiLower(std::string(trimmed(line.substr(0, equals)))) != "defaultlanguage")
            return false;
        found = utf8(AsciiLower(std::string(trimmed(line.substr(equals + 1)))));
        return true;
    });
    return found;
}
} // namespace storm::game_texts
