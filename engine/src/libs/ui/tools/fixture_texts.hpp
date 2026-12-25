#pragma once
#include "script_texts.hpp"

#include <span>
#include <string>
#include <string_view>

namespace storm::ui
{
// The text files of a fixture game (tests/ui_scripts) as the scripts read them: every key of every file is there, its
// text is its name.
struct FixtureTexts : storm::texts::TextTemplates
{
    FixtureTexts()
    {
        storm::texts::InstallTextTemplates(this);
    }
    ~FixtureTexts()
    {
        storm::texts::InstallTextTemplates(nullptr);
    }
    std::string Expand(std::string_view text, storm::texts::ScriptAccess &) override
    {
        return std::string(text);
    }
    std::string Convert(std::string_view file, std::string_view key, bool, storm::texts::ScriptAccess &) override
    {
        return "[" + std::string(file) + ":" + std::string(key) + "]";
    }
    std::string StringFromKey(std::string_view key, std::span<const std::string>) override
    {
        return std::string(key);
    }
};
} // namespace storm::ui
