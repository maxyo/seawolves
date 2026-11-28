#include "quest_texts.hpp"

#include "../string_service/named_texts.hpp"
#include "../string_service/user_string_files.hpp"

#include <algorithm>
#include <fmt/format.h>

namespace storm
{
namespace
{
using strings::detail::kBlanks;

std::string Where(std::string_view fileName, size_t line)
{
    return fmt::format("{} line {}", fileName, line);
}

std::string RecordKey(std::string_view quest, std::string_view text)
{
    return strings::FoldedName(fmt::format("{}.{}", quest, text));
}

bool IsTagged(std::string_view content)
{
    const size_t first = content.find_first_not_of(kBlanks);
    return first != std::string_view::npos && content[first] == '#';
}
} // namespace

std::vector<std::string> QuestTexts::Add(std::string_view fileName, std::string_view content)
{
    std::vector<std::string> problems;
    if (IsTagged(content))
        AddTagged(fileName, content, problems);
    else
        AddBlocks(fileName, content, problems);
    return problems;
}

const QuestTexts::Text *QuestTexts::Title(std::string_view quest) const
{
    return Find(strings::FoldedName(quest));
}

const QuestTexts::Text *QuestTexts::Record(std::string_view quest, std::string_view text) const
{
    return Find(RecordKey(quest, text));
}

const QuestTexts::Text *QuestTexts::Find(const std::string &key) const
{
    const auto found = texts_.find(key);
    return found == texts_.end() ? nullptr : &found->second;
}

void QuestTexts::Put(std::string_view key, Text text, std::vector<std::string> &problems)
{
    const std::string where = text.where;
    const auto [at, added] = texts_.try_emplace(strings::FoldedName(key), std::move(text));
    if (!added)
        problems.push_back(fmt::format("{}: \"{}\" is already in {}", where, key, at->second.where));
}

// "#QUEST id title" / "#TEXT id text": a word, an id, then text up to the next '#'.
void QuestTexts::AddTagged(std::string_view fileName, std::string_view content, std::vector<std::string> &problems)
{
    size_t at = 0;
    size_t line = 1;
    const auto skipTo = [&](size_t to) {
        to = std::min(to, content.size());
        line += std::count(content.begin() + at, content.begin() + to, '\n');
        at = to;
    };
    const auto word = [&] {
        skipTo(content.find_first_not_of(kBlanks, at));
        const size_t end = std::min(content.find_first_of(kBlanks, at), content.size());
        const auto found = content.substr(at, end - at);
        skipTo(end);
        return found;
    };
    std::string quest;
    while (true)
    {
        const auto token = word();
        if (token.empty())
            return;
        const size_t tokenLine = line;
        skipTo(content.find_first_not_of(kBlanks, at));
        const auto id = at < content.size() && content[at] == '#' ? std::string_view{} : word();
        const size_t end = std::min(content.find('#', at), content.size());
        const auto text = strings::detail::Trimmed(content.substr(at, end - at));
        skipTo(end);
        const auto where = Where(fileName, tokenLine);
        if (id.empty())
            problems.push_back(fmt::format("{}: {} without an id", where, token));
        else if (token == "#QUEST")
        {
            quest = id;
            Put(id, {std::string(text), false, where}, problems);
        }
        else if (token == "#TEXT")
        {
            if (quest.empty())
                problems.push_back(fmt::format("{}: text \"{}\" before any quest", where, id));
            else
                Put(fmt::format("{}.{}", quest, id), {std::string(text), false, where}, problems);
        }
        else
            problems.push_back(fmt::format("{}: unknown \"{}\"", where, token));
    }
}

void QuestTexts::AddBlocks(std::string_view fileName, std::string_view content, std::vector<std::string> &problems)
{
    const auto parsed = strings::ParseNamedTexts(content);
    for (const auto &problem : parsed.problems)
        problems.push_back(fmt::format("{}: {}", Where(fileName, problem.line), problem.what));
    for (const auto &entry : parsed.entries)
        Put(entry.name, {entry.text, true, Where(fileName, entry.line)}, problems);
}
} // namespace storm
