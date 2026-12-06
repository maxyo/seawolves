#pragma once

// The words of the desktop's settings screen (settings_screen.cpp) in the six languages of the interface, per option
// of the one table (graphics_options.cpp) and per value of its toggles and choices.

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace storm::render::settings_texts
{
enum Language : uint8_t
{
    Russian,
    English,
    German,
    French,
    Spanish,
    Italian,
    kLanguages,
};
using Words = std::array<const char *, kLanguages>;

struct ValueText
{
    int value;
    Words words;
};

struct OptionText
{
    const char *option;  // GraphicsOption::name
    const Words *group;  // the heading it is listed under
    Words label;
    std::span<const ValueText> values; // a toggle's and a choice's values; empty: the toggles' off/on or a number
    const char *unit;                  // after a number ("%"), or ""
};

struct ScreenWords
{
    Words title, restart, unsupported, old_games, done, keys, off, on;
};

const ScreenWords &Screen();
std::span<const OptionText> Options();
const OptionText *Find(std::string_view option);
// The game's language as its string service names it ("russian", "English", ...); kLanguages when the screen has no
// words in it.
Language FromGameLanguage(std::string_view name);
} // namespace storm::render::settings_texts
