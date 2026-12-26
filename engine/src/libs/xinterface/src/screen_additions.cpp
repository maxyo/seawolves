#include "screen_additions.hpp"

#include "string_compare.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <functional>
#include <optional>
#include <stdexcept>
#include <utility>

namespace storm::xi
{
namespace
{
std::string_view Trimmed(std::string_view text)
{
    const auto first = text.find_first_not_of(" \t\r");
    return first == std::string_view::npos ? std::string_view()
                                           : text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

// "key = value" however the line is spaced.
std::string Normal(std::string_view line)
{
    const auto equal = line.find('=');
    if (equal == std::string_view::npos)
        return std::string(Trimmed(line));
    return std::string(Trimmed(line.substr(0, equal))) + " = " + std::string(Trimmed(line.substr(equal + 1)));
}

struct Section
{
    std::string name; // empty: the lines before the first header
    std::vector<std::string> lines;
};

std::vector<Section> Sections(std::string_view ini)
{
    std::vector<Section> sections(1);
    while (!ini.empty())
    {
        const auto end = std::min(ini.find('\n'), ini.size());
        const std::string_view line = Trimmed(ini.substr(0, end));
        ini.remove_prefix(std::min(end + 1, ini.size()));
        if (line.starts_with('['))
            sections.push_back({std::string(line.substr(1, line.find(']') - 1)), {}});
        else if (!line.empty())
            sections.back().lines.emplace_back(line);
    }
    return sections;
}

Section *Find(std::vector<Section> &sections, std::string_view name)
{
    const auto found = std::ranges::find_if(sections, [&](const Section &s) { return storm::iEquals(s.name, name); });
    return found == sections.end() ? nullptr : &*found;
}

// The one line of `section` a pattern names; none: the difference is reported.
std::optional<size_t> Line(const Section &section, const std::string &pattern, std::vector<std::string> &differences)
{
    std::optional<size_t> found;
    size_t count = 0;
    for (size_t n = 0; n < section.lines.size(); ++n)
        if (!section.lines[n].starts_with(';') && storm::wildicmp(Normal(pattern), Normal(section.lines[n])))
        {
            found = n;
            ++count;
        }
    if (count == 1)
        return found;
    differences.push_back("[" + section.name + "] has " + (count ? std::to_string(count) + " lines" : "no line") +
                          " \"" + pattern + "\"");
    return std::nullopt;
}

void Apply(const ScreenAdditions::Edit &edit, std::vector<Section> &sections, std::vector<std::string> &differences)
{
    Section *section = Find(sections, edit.section);
    if (!section)
    {
        differences.push_back("there is no section [" + edit.section + "]");
        return;
    }
    // Every pattern is looked up in the game's own lines, before any is changed.
    std::vector<size_t> removed;
    for (const std::string &pattern : edit.expect)
        Line(*section, pattern, differences);
    for (const std::string &pattern : edit.remove)
        if (const auto line = Line(*section, pattern, differences))
            removed.push_back(*line);
    for (const auto &[pattern, to] : edit.move)
        if (const auto line = Line(*section, pattern, differences))
        {
            Find(sections, to)->lines.push_back(section->lines[*line]);
            removed.push_back(*line);
        }
    std::vector<std::pair<size_t, const std::string *>> replaced;
    for (const auto &[pattern, with] : edit.replace)
        if (const auto line = Line(*section, pattern, differences))
            replaced.emplace_back(*line, &with);
    for (const auto &[line, with] : replaced)
        section->lines[line] = *with;
    std::ranges::sort(removed, std::greater());
    for (const size_t line : removed)
        section->lines.erase(section->lines.begin() + static_cast<std::ptrdiff_t>(line));
    section->lines.insert(section->lines.end(), edit.add.begin(), edit.add.end());
}
} // namespace

ScreenAdditions ParseScreenAdditions(std::string name, std::string_view json)
{
    ScreenAdditions additions;
    additions.name = std::move(name);
    try
    {
        const auto parsed = nlohmann::json::parse(json);
        additions.screen = ResourceKey(parsed.at("screen").get<std::string>());
        for (const auto &line : parsed.at("sections"))
            additions.sections += line.get<std::string>() + "\n";
        std::vector<Section> added = Sections(additions.sections);
        for (const auto &entry : parsed.at("edits"))
        {
            ScreenAdditions::Edit &edit = additions.edits.emplace_back();
            edit.section = entry.at("section").get<std::string>();
            edit.expect = entry.value("expect", edit.expect);
            edit.remove = entry.value("remove", edit.remove);
            edit.replace = entry.value("replace", edit.replace);
            edit.add = entry.value("add", edit.add);
            edit.move = entry.value("move", edit.move);
            for (const auto &[pattern, to] : edit.move)
                if (!Find(added, to))
                    throw std::runtime_error("[" + edit.section + "] moves a line to " + to +
                                             ", which is no section it adds");
        }
    }
    catch (const std::exception &error)
    {
        throw std::runtime_error("The screen description " + additions.name + ": " + error.what());
    }
    return additions;
}

ExtendedScreen ExtendScreen(std::string_view ini, const ScreenAdditions &additions)
{
    ExtendedScreen extended;
    std::vector<Section> sections = Sections(ini);
    for (Section &added : Sections(additions.sections))
    {
        if (added.name.empty())
            continue;
        if (Find(sections, added.name))
            extended.differences.push_back("the screen has a section [" + added.name + "] of its own");
        sections.push_back(std::move(added));
    }
    for (const ScreenAdditions::Edit &edit : additions.edits)
        Apply(edit, sections, extended.differences);
    if (!extended.differences.empty())
        return extended;
    for (const Section &section : sections)
    {
        if (!section.name.empty())
            extended.text += "[" + section.name + "]\n";
        for (const std::string &line : section.lines)
            extended.text += line + "\n";
    }
    return extended;
}
} // namespace storm::xi
