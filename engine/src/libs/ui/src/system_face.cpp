#include "storm_ui/system_face.h"

#include <algorithm>
#include <charconv>
#include <optional>

namespace storm::ui
{
namespace
{
constexpr std::string_view kSpace = " \t\r\n";

// The value of ` name="…"` in the text of an opening tag.
std::optional<std::string_view> Attribute(std::string_view tag, std::string_view name)
{
    for (size_t at = tag.find(name); at != std::string_view::npos; at = tag.find(name, at + 1))
    {
        const size_t value = at + name.size() + 2;
        if (at == 0 || kSpace.find(tag[at - 1]) == std::string_view::npos ||
            tag.substr(at + name.size(), 2) != std::string_view("=\""))
            continue;
        const size_t end = tag.find('"', value);
        if (end != std::string_view::npos)
            return tag.substr(value, end - value);
    }
    return std::nullopt;
}

std::string_view Trimmed(std::string_view text)
{
    const size_t first = text.find_first_not_of(kSpace);
    return first == std::string_view::npos ? std::string_view()
                                           : text.substr(first, text.find_last_not_of(kSpace) - first + 1);
}

// The family's list of languages ("zh-Hant zh-Bopo", commas in older systems) names this one.
bool Speaks(std::string_view languages, std::string_view tag)
{
    for (size_t at = 0; at < languages.size();)
    {
        const size_t end = std::min(languages.find_first_of(" ,", at), languages.size());
        if (languages.substr(at, end - at) == tag)
            return true;
        at = end + 1;
    }
    return false;
}

// The next `<name …>…</name>` from `at` on: its opening tag's text and what is inside; `at` moves past it.
struct Element
{
    std::string_view tag, inside;
};
std::optional<Element> Next(std::string_view xml, std::string_view name, size_t &at)
{
    const std::string open = "<" + std::string(name), close = "</" + std::string(name) + ">";
    for (size_t begin = xml.find(open, at); begin != std::string_view::npos; begin = xml.find(open, begin + 1))
    {
        const size_t after = begin + open.size(), head = xml.find('>', after);
        if (head == std::string_view::npos)
            break;
        if (xml[after] != '>' && kSpace.find(xml[after]) == std::string_view::npos) // <familyset>
            continue;
        const size_t end = xml.find(close, head);
        if (end == std::string_view::npos)
            break;
        at = end + close.size();
        return Element{xml.substr(after, head - after), xml.substr(head + 1, end - head - 1)};
    }
    return std::nullopt;
}
} // namespace

SystemFace FaceOfAndroidList(std::string_view xml, std::string_view tag)
{
    for (size_t at = 0; const auto family = Next(xml, "family", at);)
    {
        if (!Speaks(Attribute(family->tag, "lang").value_or(""), tag))
            continue;
        for (size_t in = 0; const auto font = Next(family->inside, "font", in);)
        {
            if (Attribute(font->tag, "weight").value_or("400") != "400" ||
                Attribute(font->tag, "style").value_or("normal") != "normal" || Attribute(font->tag, "fallbackFor"))
                continue;
            SystemFace face;
            // A variable font lists its axes inside, after the file's name.
            face.path = Trimmed(font->inside.substr(0, font->inside.find('<')));
            const std::string_view index = Attribute(font->tag, "index").value_or("0");
            std::from_chars(index.data(), index.data() + index.size(), face.index);
            if (!face.path.empty())
                return face;
        }
    }
    return {};
}
} // namespace storm::ui
